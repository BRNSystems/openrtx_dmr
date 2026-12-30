/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/net_pack.h"
#include <string.h>
#include "core/pack.h"
#include "protocols/data/dmr_udp.h"

/**
 * Places in the header, and the bits of its flags.
 */
enum netPackLayout {
    POS_MARK = 0,        ///< Two bytes.
    POS_FLAGS = 2,       ///< FLAG_*.
    POS_SRC = 3,         ///< Three bytes, big endian.
    POS_DST = 6,         ///< Three bytes, big endian.
    FLAG_CONTENT = 0x01, ///< What follows is compressed.
    FLAG_HEADERS = 0x02, ///< It has short UDP headers, not an IP packet.
    FLAGS_KNOWN = FLAG_CONTENT | FLAG_HEADERS,
};

static const uint8_t mark[] = { 0x4F, 0xC5 };

static void putId(uint8_t *to, const uint32_t id)
{
    to[0] = id >> 16;
    to[1] = id >> 8;
    to[2] = id;
}

static uint32_t getId(const uint8_t *from)
{
    return ((uint32_t)from[0] << 16) | ((uint32_t)from[1] << 8) | from[2];
}

size_t netPack_make(struct dmrDataPacket *pkt, const uint8_t mode, uint8_t *out)
{
    uint8_t *body = out + NET_PACK_HEADER;
    uint8_t flags = 0;

    if ((mode == DMR_UDP_COMPRESS_OFF) || (pkt->sap != DMR_SAP_IP))
        return 0;

    // Always shorter then, even with the header
    if (dmrUdp_compress(pkt, mode))
        flags |= FLAG_HEADERS;

    size_t len = pack_compress(pkt->data, pkt->len, body, DMR_DATA_MTU);
    if ((len > 0) && (len < pkt->len))
        flags |= FLAG_CONTENT;
    else
        len = pkt->len;

    if (((flags & FLAG_HEADERS) == 0) && ((NET_PACK_HEADER + len) >= pkt->len))
        return 0;

    if ((flags & FLAG_CONTENT) == 0)
        memcpy(body, pkt->data, len);

    memcpy(&out[POS_MARK], mark, sizeof(mark));
    out[POS_FLAGS] = flags;
    putId(&out[POS_SRC], pkt->src);
    putId(&out[POS_DST], pkt->dst);
    return NET_PACK_HEADER + len;
}

bool netPack_read(struct dmrDataPacket *pkt, const uint8_t *in,
                  const size_t len)
{
    if ((len <= NET_PACK_HEADER)
        || (memcmp(&in[POS_MARK], mark, sizeof(mark)) != 0)
        || ((in[POS_FLAGS] & ~FLAGS_KNOWN) != 0))
        return false;

    const uint8_t *body = in + NET_PACK_HEADER;
    const uint8_t flags = in[POS_FLAGS];
    ssize_t size = len - NET_PACK_HEADER;

    memset(pkt, 0, sizeof(*pkt));
    if (flags & FLAG_CONTENT)
        size = pack_expand(body, size, pkt->data, sizeof(pkt->data));
    else if ((size_t)size <= sizeof(pkt->data))
        memcpy(pkt->data, body, size);
    else
        return false;

    if (size <= 0)
        return false;

    if ((flags & FLAG_HEADERS) == 0) {
        // Checks the packet, and takes the IDs from its addresses
        return dmrUdp_readIp(pkt, pkt->data, size);
    }

    pkt->src = getId(&in[POS_SRC]);
    pkt->dst = getId(&in[POS_DST]);
    pkt->len = size;
    pkt->sap = DMR_SAP_UDP_IP_HC;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->rate = DMR_DATA_RATE12;
    return dmrUdp_expand(pkt);
}

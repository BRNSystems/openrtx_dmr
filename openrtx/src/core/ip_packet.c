/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ip_packet.h"
#include "core/inet.h"
#include "core/netcard.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define STATION_MAX 0xFFFFFF
#define VERSION_IHL 0x45     ///< Version 4, header without options.
#define TTL 64
#define FRAGMENT_MASK 0x3FFF ///< More fragments, and the offset.

/// RFC 791, 3.1.
enum ipOffset {
    IP_LENGTH = 2,
    IP_FRAGMENT = 6,
    IP_TTL = 8,
    IP_CHECKSUM = 10,
    IP_DST = 16,
};

/// RFC 768.
enum udpOffset {
    UDP_SRC = 0,
    UDP_DST = 2,
    UDP_LENGTH = 4,
    UDP_CHECKSUM = 6,
};

void ipPacket_finish(struct dmrDataPacket *pkt, const uint32_t src,
                     const uint32_t dst, const uint8_t protocol,
                     const size_t len)
{
    uint8_t *ip = pkt->data;

    pkt->src = src;
    pkt->dst = dst & STATION_MAX;
    pkt->len = IP_PACKET_HEADER + len;
    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->rate = DMR_DATA_RATE12;

    memset(ip, 0x00, IP_PACKET_HEADER);
    ip[0] = VERSION_IHL;
    putBe16(ip + IP_LENGTH, pkt->len);
    ip[IP_TTL] = TTL;
    ip[IP_PACKET_PROTO] = protocol;
    putBe32(ip + IP_PACKET_SRC, NETCARD_IP(src));
    putBe32(ip + IP_DST, dst);
    putBe16(ip + IP_CHECKSUM, inet_checksum(ip, IP_PACKET_HEADER));
}

/*
 * Checksum of a UDP datagram with the addresses; 0 if it is right.
 */
static uint16_t udpChecksum(const uint32_t src, const uint32_t dst,
                            const uint8_t *udp, const size_t len)
{
    uint8_t pseudo[12] = { 0 };

    putBe32(pseudo, src);
    putBe32(pseudo + 4, dst);
    pseudo[9] = IP_PROTO_UDP;
    putBe16(pseudo + 10, len);
    return inet_fold(inet_sum(inet_sum(0, pseudo, sizeof(pseudo)), udp, len));
}

void ipPacket_finishUdp(struct dmrDataPacket *pkt, const uint32_t src,
                        const uint32_t dst, const uint16_t dstPort,
                        const uint16_t srcPort, const size_t len)
{
    uint8_t *udp = pkt->data + IP_PACKET_HEADER;
    const size_t total = IP_PACKET_UDP_HEADER + len;

    putBe16(udp + UDP_SRC, srcPort);
    putBe16(udp + UDP_DST, dstPort);
    putBe16(udp + UDP_LENGTH, total);
    putBe16(udp + UDP_CHECKSUM, 0);
    const uint16_t sum = udpChecksum(NETCARD_IP(src), dst, udp, total);
    putBe16(udp + UDP_CHECKSUM, (sum != 0) ? sum : UINT16_MAX);
    ipPacket_finish(pkt, src, dst, IP_PROTO_UDP, total);
}

size_t ipPacket_length(const struct dmrDataPacket *pkt, const uint32_t own)
{
    const uint8_t *ip = pkt->data;

    if ((pkt->len < IP_PACKET_HEADER) || (ip[0] != VERSION_IHL)
        || (inet_checksum(ip, IP_PACKET_HEADER) != 0))
        return 0;

    // Padding may follow the packet
    const size_t len = getBe16(ip + IP_LENGTH);
    if ((len < IP_PACKET_HEADER) || (len > pkt->len)
        || ((getBe16(ip + IP_FRAGMENT) & FRAGMENT_MASK) != 0)
        || (getBe32(ip + IP_PACKET_SRC) != NETCARD_IP(pkt->src))
        || (getBe32(ip + IP_DST) != NETCARD_IP(own)))
        return 0;

    return len;
}

int ipPacket_udp(const uint8_t *ip, const size_t size, const uint8_t **data)
{
    const uint8_t *udp = ip + IP_PACKET_HEADER;

    if (size < (IP_PACKET_HEADER + IP_PACKET_UDP_HEADER))
        return -EBADMSG;

    const size_t len = getBe16(udp + UDP_LENGTH);
    if ((len < IP_PACKET_UDP_HEADER) || (len > (size - IP_PACKET_HEADER)))
        return -EBADMSG;
    // 0: the sender made no checksum
    if ((getBe16(udp + UDP_CHECKSUM) != 0)
        && (udpChecksum(getBe32(ip + IP_PACKET_SRC), getBe32(ip + IP_DST), udp,
                        len)
            != 0))
        return -EBADMSG;

    *data = udp + IP_PACKET_UDP_HEADER;
    return len - IP_PACKET_UDP_HEADER;
}

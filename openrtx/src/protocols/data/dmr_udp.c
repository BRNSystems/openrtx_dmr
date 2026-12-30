/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dmr_udp.h"
#include <string.h>

#define IPV4_HEADER_BYTES 20
#define UDP_HEADER_BYTES 8
#define IP_TTL 64
#define MOTOROLA_RADIO_NET 12 ///< Radio N has IPv4 address 12.N.

/* IPv4 fields */
enum ipField {
    IPV4_VERSION_IHL = 0x45, ///< Version 4, 20-byte header.
    IP_PROTO_UDP = 17,
};

static void put16(uint8_t *dst, const uint16_t value)
{
    dst[0] = (value >> 8) & 0xFF;
    dst[1] = value & 0xFF;
}

static uint16_t get16(const uint8_t *src)
{
    return (src[0] << 8) | src[1];
}

static void putIpAddress(uint8_t *dst, const uint32_t id)
{
    dst[0] = MOTOROLA_RADIO_NET;
    dst[1] = (id >> 16) & 0xFF;
    dst[2] = (id >> 8) & 0xFF;
    dst[3] = id & 0xFF;
}

/*
 * One's complement sum of 16-bit words, RFC 1071, carried on from sum.
 */
static uint32_t inetSum(uint32_t sum, const uint8_t *data, const size_t len)
{
    for (size_t i = 0; i < len; i += 2) {
        uint16_t word = data[i] << 8;
        if ((i + 1) < len)
            word |= data[i + 1];
        sum += word;
    }

    return sum;
}

static uint16_t inetFold(uint32_t sum)
{
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);

    return ~sum & 0xFFFF;
}

void dmrUdp_wrap(struct dmrDataPacket *pkt, const size_t payloadLen,
                 const uint32_t src, const uint32_t dst, const uint16_t port,
                 const uint16_t ipId)
{
    uint8_t *ip = pkt->data;
    uint8_t *udp = pkt->data + IPV4_HEADER_BYTES;
    uint16_t udpLen = UDP_HEADER_BYTES + payloadLen;

    memset(ip, 0x00, DMR_UDP_HEADER_BYTES);
    ip[0] = IPV4_VERSION_IHL;
    put16(ip + 2, IPV4_HEADER_BYTES + udpLen);
    put16(ip + 4, ipId);
    ip[8] = IP_TTL;
    ip[9] = IP_PROTO_UDP;
    putIpAddress(ip + 12, src);
    putIpAddress(ip + 16, dst);
    put16(ip + 10, inetFold(inetSum(0, ip, IPV4_HEADER_BYTES)));

    put16(udp, port);
    put16(udp + 2, port);
    put16(udp + 4, udpLen);

    // UDP checksum over the pseudo header, the UDP header and the payload
    uint8_t pseudo[12];
    memcpy(pseudo, ip + 12, 8);
    pseudo[8] = 0;
    pseudo[9] = IP_PROTO_UDP;
    put16(pseudo + 10, udpLen);

    uint16_t sum =
        inetFold(inetSum(inetSum(0, pseudo, sizeof(pseudo)), udp, udpLen));
    put16(udp + 6, (sum == 0) ? 0xFFFF : sum);

    pkt->src = src;
    pkt->dst = dst;
    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->dd = DMR_DD_BINARY;
    pkt->rate = DMR_DATA_RATE12;
    pkt->len = DMR_UDP_HEADER_BYTES + payloadLen;
}

bool dmrUdp_unwrap(const struct dmrDataPacket *pkt, uint16_t *port,
                   const uint8_t **payload, size_t *len)
{
    const uint8_t *ip = pkt->data;

    if ((pkt->format == DMR_DATA_DEFINED) || (pkt->sap != DMR_SAP_IP)
        || (pkt->len < DMR_UDP_HEADER_BYTES) || ((ip[0] >> 4) != 4)
        || (ip[9] != IP_PROTO_UDP))
        return false;

    size_t ipLen = (ip[0] & 0x0F) * 4;
    size_t total = get16(ip + 2);
    if ((ipLen < IPV4_HEADER_BYTES) || (total > pkt->len)
        || (total < (ipLen + UDP_HEADER_BYTES)))
        return false;

    const uint8_t *udp = ip + ipLen;
    *port = get16(udp + 2);
    *payload = udp + UDP_HEADER_BYTES;
    *len = total - ipLen - UDP_HEADER_BYTES;
    return true;
}

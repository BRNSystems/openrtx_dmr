/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dmr_icmp.h"
#include "core/inet.h"
#include "core/utils.h"
#include <string.h>

#define IP_HEADER 20
#define IP_VERSION_IHL 0x45 ///< Version 4, header without options.
#define IP_TTL 64
#define IP_PROTO_ICMP 1
#define IP_FRAGMENT_MASK 0x3FFF ///< More fragments, and the offset.
#define RADIO_NET 12            ///< Radio N has the address 12.N.

/// Offsets of the IPv4 fields used.
enum ipOffset {
    IP_LENGTH = 2,
    IP_ID = 4,
    IP_FRAGMENT = 6,
    IP_TTL_AT = 8,
    IP_PROTO = 9,
    IP_CHECKSUM = 10,
    IP_SRC = 12,
    IP_DST = 16,
};

/// Offsets of the echo fields after the IPv4 header.
enum icmpOffset {
    ICMP_TYPE = 0,
    ICMP_CODE = 1,
    ICMP_CHECKSUM = 2,
    ICMP_ID = 4,
    ICMP_SEQ = 6,
    ICMP_DATA = 8,
};

static void put16(uint8_t *dst, const uint16_t value)
{
    dst[0] = value >> 8;
    dst[1] = value & 0xFF;
}

static uint16_t get16(const uint8_t *src)
{
    return (src[0] << 8) | src[1];
}

static void putAddress(uint8_t *dst, const uint32_t id)
{
    dst[0] = RADIO_NET;
    dst[1] = (id >> 16) & 0xFF;
    dst[2] = (id >> 8) & 0xFF;
    dst[3] = id & 0xFF;
}

static bool isAddress(const uint8_t *ip, const uint32_t id)
{
    uint8_t expected[4];

    putAddress(expected, id);
    return memcmp(ip, expected, sizeof(expected)) == 0;
}

/*
 * Addresses and checksums, once all else is in place.
 */
static void finish(struct dmrDataPacket *pkt)
{
    uint8_t *ip = pkt->data;
    uint8_t *icmp = ip + IP_HEADER;

    putAddress(ip + IP_SRC, pkt->src);
    putAddress(ip + IP_DST, pkt->dst);
    put16(ip + IP_CHECKSUM, 0);
    put16(ip + IP_CHECKSUM, inet_checksum(ip, IP_HEADER));
    put16(icmp + ICMP_CHECKSUM, 0);
    put16(icmp + ICMP_CHECKSUM, inet_checksum(icmp, pkt->len - IP_HEADER));

    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->rate = DMR_DATA_RATE12;
}

void dmrIcmp_request(struct dmrDataPacket *pkt, const uint32_t src,
                     const uint32_t dst, const struct dmrEcho *echo,
                     const size_t dataLen)
{
    uint8_t *ip = pkt->data;
    uint8_t *icmp = ip + IP_HEADER;

    memset(pkt, 0x00, sizeof(*pkt));
    pkt->src = src;
    pkt->dst = dst;
    pkt->len = DMR_ICMP_HEADER_BYTES + dataLen;

    ip[0] = IP_VERSION_IHL;
    put16(ip + IP_LENGTH, pkt->len);
    put16(ip + IP_ID, echo->seq);
    ip[IP_TTL_AT] = IP_TTL;
    ip[IP_PROTO] = IP_PROTO_ICMP;

    icmp[ICMP_TYPE] = DMR_ICMP_ECHO;
    put16(icmp + ICMP_ID, echo->id);
    put16(icmp + ICMP_SEQ, echo->seq);
    for (size_t i = 0; i < dataLen; i++)
        icmp[ICMP_DATA + i] = i & 0xFF;
    finish(pkt);
}

/*
 * Length of an ICMP message to one radio, whole and with right checksums,
 * else 0.
 */
static size_t messageLength(const struct dmrDataPacket *pkt)
{
    const uint8_t *ip = pkt->data;
    const uint8_t *icmp = ip + IP_HEADER;

    if ((pkt->format == DMR_DATA_DEFINED) || (pkt->sap != DMR_SAP_IP)
        || pkt->group || (pkt->len < DMR_ICMP_HEADER_BYTES)
        || (ip[0] != IP_VERSION_IHL) || (ip[IP_PROTO] != IP_PROTO_ICMP))
        return 0;

    // Padding may follow the packet
    const size_t len = get16(ip + IP_LENGTH);
    if ((len < DMR_ICMP_HEADER_BYTES) || (len > pkt->len)
        || ((get16(ip + IP_FRAGMENT) & IP_FRAGMENT_MASK) != 0)
        || !isAddress(ip + IP_SRC, pkt->src)
        || !isAddress(ip + IP_DST, pkt->dst)
        || (inet_checksum(ip, IP_HEADER) != 0)
        || (inet_checksum(icmp, len - IP_HEADER) != 0))
        return 0;

    return len - IP_HEADER;
}

static void readEcho(const uint8_t *icmp, struct dmrEcho *echo)
{
    echo->type = icmp[ICMP_TYPE];
    echo->id = get16(icmp + ICMP_ID);
    echo->seq = get16(icmp + ICMP_SEQ);
}

bool dmrIcmp_parse(const struct dmrDataPacket *pkt, struct dmrEcho *echo)
{
    const uint8_t *icmp = pkt->data + IP_HEADER;

    if (messageLength(pkt) == 0)
        return false;

    readEcho(icmp, echo);
    return ((echo->type == DMR_ICMP_ECHO)
            || (echo->type == DMR_ICMP_ECHO_REPLY))
        && (icmp[ICMP_CODE] == 0);
}

bool dmrIcmp_parseError(const struct dmrDataPacket *pkt, uint32_t *station,
                        struct dmrEcho *echo)
{
    const uint8_t *icmp = pkt->data + IP_HEADER;
    const uint8_t *asked = icmp + ICMP_DATA; // Our request, from its header on
    const size_t len = messageLength(pkt);

    if ((len < (ICMP_DATA + DMR_ICMP_HEADER_BYTES))
        || ((icmp[ICMP_TYPE] != DMR_ICMP_UNREACHABLE)
            && (icmp[ICMP_TYPE] != DMR_ICMP_TIME_EXCEEDED)))
        return false;
    if ((asked[0] != IP_VERSION_IHL) || (asked[IP_PROTO] != IP_PROTO_ICMP)
        || !isAddress(asked + IP_SRC, pkt->dst)
        || (asked[IP_DST] != RADIO_NET)
        || (asked[IP_HEADER + ICMP_TYPE] != DMR_ICMP_ECHO))
        return false;

    readEcho(asked + IP_HEADER, echo);
    echo->type = icmp[ICMP_TYPE];
    *station = (asked[IP_DST + 1] << 16) | get16(asked + IP_DST + 2);
    return true;
}

void dmrIcmp_reply(struct dmrDataPacket *pkt)
{
    const uint32_t asker = pkt->src;

    pkt->src = pkt->dst;
    pkt->dst = asker;
    pkt->len = get16(pkt->data + IP_LENGTH);
    pkt->data[IP_TTL_AT] = IP_TTL;
    pkt->data[IP_HEADER + ICMP_TYPE] = DMR_ICMP_ECHO_REPLY;
    finish(pkt);
}

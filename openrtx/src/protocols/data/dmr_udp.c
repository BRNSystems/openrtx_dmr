/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dmr_udp.h"
#include <stddef.h>
#include <string.h>

#include "core/inet.h"
#include "core/utils.h"

#define IPV4_HEADER_BYTES 20
#define UDP_HEADER_BYTES 8
#define IP_TTL 64
#define MOTOROLA_RADIO_NET 12 ///< Radio N has IPv4 address 12.N.
#define TALKGROUP_NET 225     ///< Talkgroup N has IPv4 address 225.N.

// Compressed header, ETSI TS 102 361-3 table 7.14, without port fields
#define COMPRESSED_BYTES 5
#define COMPRESSED_BYTES_MAX (COMPRESSED_BYTES + 4)
#define OPCODE_BIT 0x80 ///< Of octets 3 and 4: 0 in the only format there is.
#define IP_FRAGMENT_MASK 0x3FFF   ///< More fragments, and the offset.
#define DMR_SERVICE_PORT_MIN 4000 ///< Presence, text and location servers.
#define DMR_SERVICE_PORT_MAX 4099

/// Port identifiers of the compressed header, 0: the port itself follows.
static const struct {
    uint8_t id;
    uint16_t port;
} portIds[] = {
    { 1, 5016 },  // Text message
    { 2, 5017 },  // Location
    { 98, 4007 }, // Motorola text message
};

/// First octet of the address, by the network identifier in the header.
static const uint8_t networks[] = {
    MOTOROLA_RADIO_NET, // The radio
    13,                 // The computer at a radio
    TALKGROUP_NET,      // Talkgroups
};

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

static void putIpAddress(uint8_t *dst, const uint8_t net, const uint32_t id)
{
    dst[0] = net;
    dst[1] = (id >> 16) & 0xFF;
    dst[2] = (id >> 8) & 0xFF;
    dst[3] = id & 0xFF;
}

/*
 * ID of the radio or talkgroup with an address.
 */
static uint32_t getId(const uint8_t *address)
{
    return (address[1] << 16) | (address[2] << 8) | address[3];
}

/*
 * Fill in the lengths and checksums of a datagram; everything else is in
 * place, the checksums zero.
 */
static void finishHeaders(uint8_t *ip, const size_t payloadLen)
{
    uint8_t *udp = ip + IPV4_HEADER_BYTES;
    const uint16_t udpLen = UDP_HEADER_BYTES + payloadLen;

    put16(ip + 2, IPV4_HEADER_BYTES + udpLen);
    put16(ip + 10, inet_checksum(ip, IPV4_HEADER_BYTES));
    put16(udp + 4, udpLen);

    // UDP checksum over the pseudo header, the UDP header and the payload
    uint8_t pseudo[12];
    memcpy(pseudo, ip + 12, 8);
    pseudo[8] = 0;
    pseudo[9] = IP_PROTO_UDP;
    put16(pseudo + 10, udpLen);

    const uint16_t sum =
        inet_fold(inet_sum(inet_sum(0, pseudo, sizeof(pseudo)), udp, udpLen));
    put16(udp + 6, (sum == 0) ? 0xFFFF : sum);
}

static void wrap(struct dmrDataPacket *pkt, const size_t payloadLen,
                 const uint32_t src, const uint8_t net, const uint32_t dst,
                 const uint16_t port, const uint16_t ipId)
{
    uint8_t *ip = pkt->data;
    uint8_t *udp = pkt->data + IPV4_HEADER_BYTES;

    memset(ip, 0x00, DMR_UDP_HEADER_BYTES);
    ip[0] = IPV4_VERSION_IHL;
    put16(ip + 4, ipId);
    ip[8] = IP_TTL;
    ip[9] = IP_PROTO_UDP;
    putIpAddress(ip + 12, MOTOROLA_RADIO_NET, src);
    putIpAddress(ip + 16, net, dst);
    put16(udp, port);
    put16(udp + 2, port);
    finishHeaders(ip, payloadLen);

    pkt->src = src;
    pkt->dst = dst;
    pkt->sap = DMR_SAP_IP;
    pkt->group = (net == TALKGROUP_NET);
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->dd = DMR_DD_BINARY;
    pkt->rate = DMR_DATA_RATE12;
    pkt->len = DMR_UDP_HEADER_BYTES + payloadLen;
}

void dmrUdp_wrap(struct dmrDataPacket *pkt, const size_t payloadLen,
                 const uint32_t src, const uint32_t dst, const uint16_t port,
                 const uint16_t ipId)
{
    wrap(pkt, payloadLen, src, MOTOROLA_RADIO_NET, dst, port, ipId);
}

void dmrUdp_wrapGroup(struct dmrDataPacket *pkt, const size_t payloadLen,
                      const uint32_t src, const uint32_t group,
                      const uint16_t port, const uint16_t ipId)
{
    wrap(pkt, payloadLen, src, TALKGROUP_NET, group, port, ipId);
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

bool dmrUdp_readIp(struct dmrDataPacket *pkt, const uint8_t *ip,
                   const size_t len)
{
    if ((len < IPV4_HEADER_BYTES) || (len > DMR_DATA_MTU)
        || ((ip[0] >> 4) != 4))
        return false;

    const size_t headerLen = (ip[0] & 0x0F) * 4;
    const size_t total = get16(ip + 2);
    if ((headerLen < IPV4_HEADER_BYTES) || (headerLen > total) || (total > len)
        || (inet_checksum(ip, headerLen) != 0))
        return false;

    const bool group = (ip[16] == TALKGROUP_NET);
    if ((ip[12] != MOTOROLA_RADIO_NET)
        || ((ip[16] != MOTOROLA_RADIO_NET) && !group))
        return false;

    memset(pkt, 0x00, offsetof(struct dmrDataPacket, data));
    pkt->src = getId(ip + 12);
    pkt->dst = getId(ip + 16);
    pkt->group = group;
    pkt->sap = DMR_SAP_IP;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->rate = DMR_DATA_RATE12;
    pkt->len = total;
    memmove(pkt->data, ip, total);
    return true;
}

static uint8_t idOfPort(const uint16_t port)
{
    for (size_t i = 0; i < ARRAY_SIZE(portIds); i++) {
        if (portIds[i].port == port)
            return portIds[i].id;
    }

    return 0;
}

/*
 * True if an address is that of a radio: 12 and its ID.
 */
static bool isAddressOf(const uint8_t *ip, const uint32_t id)
{
    uint8_t address[4];

    putIpAddress(address, MOTOROLA_RADIO_NET, id);
    return memcmp(ip, address, sizeof(address)) == 0;
}

static bool isServicePort(const uint16_t port)
{
    return (port >= DMR_SERVICE_PORT_MIN) && (port <= DMR_SERVICE_PORT_MAX);
}

bool dmrUdp_compress(struct dmrDataPacket *pkt, const uint8_t mode)
{
    const uint8_t *ip = pkt->data;
    const uint8_t *udp = pkt->data + IPV4_HEADER_BYTES;

    if ((mode == DMR_UDP_COMPRESS_OFF) || (pkt->sap != DMR_SAP_IP) || pkt->group
        || (pkt->len < DMR_UDP_HEADER_BYTES))
        return false;

    // Nothing the receiver could not rebuild
    if ((ip[0] != IPV4_VERSION_IHL) || (ip[9] != IP_PROTO_UDP)
        || (get16(ip + 2) != pkt->len)
        || ((get16(ip + 6) & IP_FRAGMENT_MASK) != 0)
        || (get16(udp + 4) != (pkt->len - IPV4_HEADER_BYTES))
        || (isAddressOf(ip + 12, pkt->src) == false)
        || (isAddressOf(ip + 16, pkt->dst) == false))
        return false;

    const uint16_t srcPort = get16(udp);
    const uint16_t dstPort = get16(udp + 2);
    if ((mode != DMR_UDP_COMPRESS_ALL)
        && (isServicePort(srcPort) || isServicePort(dstPort)))
        return false;

    // Networks 0, the radios', at both ends
    uint8_t header[COMPRESSED_BYTES_MAX] = { ip[4], ip[5] };
    size_t len = COMPRESSED_BYTES;
    header[3] = idOfPort(srcPort);
    header[4] = idOfPort(dstPort);
    if (header[3] == 0) {
        put16(header + len, srcPort);
        len += 2;
    }
    if (header[4] == 0) {
        put16(header + len, dstPort);
        len += 2;
    }

    const size_t payloadLen = pkt->len - DMR_UDP_HEADER_BYTES;
    memmove(pkt->data + len, pkt->data + DMR_UDP_HEADER_BYTES, payloadLen);
    memcpy(pkt->data, header, len);
    pkt->len = len + payloadLen;
    pkt->sap = DMR_SAP_UDP_IP_HC;
    return true;
}

/*
 * Port of an identifier, or from the port fields of a compressed header.
 *
 * @param pos: offset of the next port field, moved past it.
 * @return false if the identifier is not known or the field is missing.
 */
static bool expandPort(const struct dmrDataPacket *pkt, const uint8_t id,
                       size_t *pos, uint16_t *port)
{
    if (id == 0) {
        if ((*pos + 2) > pkt->len)
            return false;
        *port = get16(pkt->data + *pos);
        *pos += 2;
        return true;
    }

    for (size_t i = 0; i < ARRAY_SIZE(portIds); i++) {
        if (portIds[i].id == id) {
            *port = portIds[i].port;
            return true;
        }
    }

    return false;
}

bool dmrUdp_expand(struct dmrDataPacket *pkt)
{
    const uint8_t *header = pkt->data;
    size_t pos = COMPRESSED_BYTES;
    uint16_t srcPort;
    uint16_t dstPort;

    if ((pkt->format == DMR_DATA_DEFINED) || (pkt->sap != DMR_SAP_UDP_IP_HC)
        || (pkt->len < COMPRESSED_BYTES)
        || (((header[3] | header[4]) & OPCODE_BIT) != 0))
        return false;

    const uint8_t srcNet = header[2] >> 4;
    const uint8_t dstNet = header[2] & 0x0F;
    if ((srcNet >= ARRAY_SIZE(networks)) || (dstNet >= ARRAY_SIZE(networks))
        || (expandPort(pkt, header[3], &pos, &srcPort) == false)
        || (expandPort(pkt, header[4], &pos, &dstPort) == false))
        return false;

    const size_t payloadLen = pkt->len - pos;
    if ((DMR_UDP_HEADER_BYTES + payloadLen) > sizeof(pkt->data))
        return false;

    uint8_t *ip = pkt->data;
    uint8_t *udp = pkt->data + IPV4_HEADER_BYTES;
    const uint16_t ipId = get16(header);
    memmove(pkt->data + DMR_UDP_HEADER_BYTES, pkt->data + pos, payloadLen);
    memset(ip, 0x00, DMR_UDP_HEADER_BYTES);
    ip[0] = IPV4_VERSION_IHL;
    put16(ip + 4, ipId);
    ip[8] = IP_TTL;
    ip[9] = IP_PROTO_UDP;
    putIpAddress(ip + 12, networks[srcNet], pkt->src);
    putIpAddress(ip + 16, networks[dstNet], pkt->dst);
    put16(udp, srcPort);
    put16(udp + 2, dstPort);
    finishHeaders(ip, payloadLen);

    pkt->len = DMR_UDP_HEADER_BYTES + payloadLen;
    pkt->sap = DMR_SAP_IP;
    return true;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/inet.h"
#include "core/netcard.h"

#include <string.h>

#define ETH_HEADER 14
#define IP_HEADER 20
#define UDP_HEADER 8
#define ICMP_HEADER 8
#define ARP_BYTES 28
#define FRAME_MIN 60            ///< Shortest Ethernet frame, without its FCS.

#define NETWORK 0x0C000000U     ///< 12.0.0.0/8, radio N is 12.N.
#define NETWORK_MASK 0xFF000000U
#define PC_IP_NO_ID 0x0CFFFF02U ///< 12.255.255.2, without an own ID.
#define IP_BROADCAST 0xFFFFFFFFU
#define IP_DONT_FRAGMENT 0x4000
#define IP_FRAGMENT_MASK 0x3FFF ///< More fragments, and the offset.
#define IP_OFFSET_MASK 0x1FFF
#define IP_MORE_FRAGMENTS 0x2000
#define IP_PLAIN_HEADER 0x45    ///< IPv4, a header of 5 words.
#define FRAGMENT_DATA (((NETCARD_MTU - IP_HEADER) / 8) * 8)
#define IP_TTL 64
#define ERROR_PERIOD_MS 1000

// Fixed part of a DHCP message (RFC 2131, 2)
#define DHCP_FIXED 236
#define DHCP_OPTIONS (DHCP_FIXED + 4)
#define DHCP_BYTES 300 ///< Some clients drop shorter ones.
#define DHCP_COOKIE 0x63825363U
#define DHCP_LEASE_S 86400U

enum etherType {
    ETHER_IPV4 = 0x0800,
    ETHER_ARP = 0x0806,
};

enum ipProtocol {
    IP_ICMP = 1,
    IP_TCP = 6,
    IP_UDP = 17,
};

enum icmpType {
    ICMP_ECHO_REPLY = 0,
    ICMP_UNREACHABLE = 3,
    ICMP_ECHO = 8,
    ICMP_TIME_EXCEEDED = 11,
};

enum udpPort {
    PORT_DHCP_SERVER = 67,
    PORT_DHCP_CLIENT = 68,
};

/// DHCP options used, RFC 2132.
enum dhcpOption {
    OPTION_PAD = 0,
    OPTION_MASK = 1,
    OPTION_MTU = 26,
    OPTION_REQUESTED_IP = 50,
    OPTION_LEASE = 51,
    OPTION_TYPE = 53,
    OPTION_SERVER = 54,
    OPTION_END = 255,
};

enum dhcpType {
    DHCP_DISCOVER = 1,
    DHCP_OFFER = 2,
    DHCP_REQUEST = 3,
    DHCP_ACK = 5,
    DHCP_NAK = 6,
    DHCP_INFORM = 8,
};

static uint16_t getBe16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static uint32_t getBe32(const uint8_t *p)
{
    return ((uint32_t)getBe16(p) << 16) | getBe16(p + 2);
}

static void putBe16(uint8_t *p, const uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value & 0xFF;
}

static void putBe32(uint8_t *p, const uint32_t value)
{
    putBe16(p, value >> 16);
    putBe16(p + 2, value & 0xFFFF);
}

static uint32_t pcIp(const struct netcard *net)
{
    return (net->ownId != 0) ? (NETWORK | net->ownId) : PC_IP_NO_ID;
}

/*
 * True for the address of a single radio other than the own one.
 */
static bool isOtherRadio(const struct netcard *net, const uint32_t ip)
{
    const uint32_t id = ip & ~NETWORK_MASK;

    return ((ip & NETWORK_MASK) == NETWORK) && (id != 0)
        && (id <= NETCARD_ID_MAX) && (id != net->ownId);
}

/*
 * Bytes of the IPv4 packet in data, 0 if it is not a valid one.
 */
static size_t ipLength(const uint8_t *data, const size_t len)
{
    if ((len < IP_HEADER) || ((data[0] >> 4) != 4))
        return 0;

    const size_t header = (data[0] & 0x0F) * 4;
    const size_t total = getBe16(data + 2);
    if ((header < IP_HEADER) || (total < header) || (total > len)
        || (inet_checksum(data, header) != 0))
        return 0;

    return total;
}

/*
 * Ethernet header of a frame for the PC.
 *
 * @return bytes to send, len or more: short frames are padded.
 */
static size_t closeFrame(const struct netcard *net, uint8_t *out,
                         const enum etherType type, const size_t len)
{
    memcpy(out, net->pcMac, NETCARD_MAC_BYTES);
    memcpy(out + 6, net->radioMac, NETCARD_MAC_BYTES);
    putBe16(out + 12, type);
    if (len >= FRAME_MIN)
        return len;

    memset(out + len, 0x00, FRAME_MIN - len);
    return FRAME_MIN;
}

/*
 * IPv4 header of a packet from the radio itself, payload in place.
 */
static size_t closeIp(struct netcard *net, uint8_t *out,
                      const enum ipProtocol protocol, const uint32_t dst,
                      const size_t payload)
{
    uint8_t *ip = out + ETH_HEADER;

    memset(ip, 0x00, IP_HEADER);
    ip[0] = IP_PLAIN_HEADER;
    putBe16(ip + 2, IP_HEADER + payload);
    putBe16(ip + 4, net->ipId++);
    ip[8] = IP_TTL;
    ip[9] = protocol;
    putBe32(ip + 12, NETCARD_RADIO_IP);
    putBe32(ip + 16, dst);
    putBe16(ip + 10, inet_checksum(ip, IP_HEADER));

    return closeFrame(net, out, ETHER_IPV4, ETH_HEADER + IP_HEADER + payload);
}

/*
 * UDP header of a datagram from the radio itself, payload in place. Without
 * a checksum, which IPv4 allows: the USB cable has its own.
 */
static size_t closeUdp(struct netcard *net, uint8_t *out, const uint32_t dst,
                       const uint16_t srcPort, const uint16_t dstPort,
                       const size_t payload)
{
    uint8_t *udp = out + ETH_HEADER + IP_HEADER;

    putBe16(udp, srcPort);
    putBe16(udp + 2, dstPort);
    putBe16(udp + 4, UDP_HEADER + payload);
    putBe16(udp + 6, 0);

    return closeIp(net, out, IP_UDP, dst, UDP_HEADER + payload);
}

/*
 * Every radio is behind our own MAC address. The PC's address is not
 * answered for: it asks for it to find out whether it is free.
 */
static size_t answerArp(const struct netcard *net, const uint8_t *arp,
                        const size_t len, uint8_t *answer)
{
    static const uint8_t request[] = { 0, 1, 8, 0, 6, 4, 0, 1 };

    if ((len < ARP_BYTES) || (memcmp(arp, request, sizeof(request)) != 0))
        return 0;

    const uint32_t wanted = getBe32(arp + 24);
    if ((wanted != NETCARD_RADIO_IP) && (isOtherRadio(net, wanted) == false))
        return 0;

    uint8_t *out = answer + ETH_HEADER;
    memcpy(out, request, sizeof(request));
    out[7] = 2; // Reply
    memcpy(out + 8, net->radioMac, NETCARD_MAC_BYTES);
    putBe32(out + 14, wanted);
    memcpy(out + 18, arp + 8, NETCARD_MAC_BYTES + 4);

    return closeFrame(net, answer, ETHER_ARP, ETH_HEADER + ARP_BYTES);
}

/*
 * Find an option of a DHCP message with at least min bytes.
 */
static const uint8_t *dhcpOption(const uint8_t *msg, const size_t len,
                                 const enum dhcpOption option,
                                 const uint8_t min)
{
    size_t pos = DHCP_OPTIONS;

    while (((pos + 1) < len) && (msg[pos] != OPTION_END)) {
        if (msg[pos] == OPTION_PAD) {
            pos++;
            continue;
        }

        const size_t next = pos + 2 + msg[pos + 1];
        if (next > len)
            break;
        if ((msg[pos] == option) && (msg[pos + 1] >= min))
            return msg + pos + 2;
        pos = next;
    }

    return NULL;
}

static uint8_t *putOption32(uint8_t *p, const enum dhcpOption option,
                            const uint32_t value)
{
    p[0] = option;
    p[1] = 4;
    putBe32(p + 2, value);
    return p + 6;
}

/*
 * Type of the answer to a DHCP message, 0 for none.
 */
static uint8_t dhcpAnswerType(const struct netcard *net, const uint8_t *msg,
                              const size_t len)
{
    const uint8_t *type = dhcpOption(msg, len, OPTION_TYPE, 1);
    const uint8_t *server = dhcpOption(msg, len, OPTION_SERVER, 4);
    const uint8_t *wanted = dhcpOption(msg, len, OPTION_REQUESTED_IP, 4);

    if (type == NULL)
        return 0;

    switch (*type) {
        case DHCP_DISCOVER:
            return DHCP_OFFER;

        case DHCP_INFORM:
            return DHCP_ACK;

        case DHCP_REQUEST: {
            if ((server != NULL) && (getBe32(server) != NETCARD_RADIO_IP))
                return 0;
            // A renewal has the address in use, ciaddr, instead
            const uint32_t ip = getBe32((wanted != NULL) ? wanted : msg + 12);
            return (ip == pcIp(net)) ? DHCP_ACK : DHCP_NAK;
        }

        default:
            return 0;
    }
}

/*
 * The one address there is, for the PC. No router and no name server: its
 * Internet traffic must not come here.
 */
static size_t answerDhcp(struct netcard *net, const uint8_t *msg,
                         const size_t len, uint8_t *answer)
{
    if ((len < DHCP_OPTIONS) || (msg[0] != 1)
        || (getBe32(msg + DHCP_FIXED) != DHCP_COOKIE))
        return 0;

    const uint8_t type = dhcpAnswerType(net, msg, len);
    if (type == 0)
        return 0;

    uint8_t *out = answer + NETCARD_UDP_OFFSET;
    memset(out, 0x00, DHCP_BYTES);
    memcpy(out, msg, 8);            // Operation, hardware, transaction
    out[0] = 2;                     // Reply
    out[3] = 0;
    memcpy(out + 10, msg + 10, 2);  // Flags
    memcpy(out + 24, msg + 24, 20); // Relay and hardware address
    putBe32(out + DHCP_FIXED, DHCP_COOKIE);

    const uint8_t *asked = dhcpOption(msg, len, OPTION_TYPE, 1);
    const bool inform = (*asked == DHCP_INFORM);
    if (inform)
        memcpy(out + 12, msg + 12, 4);
    else if (type != DHCP_NAK)
        putBe32(out + 16, pcIp(net));

    uint8_t *p = out + DHCP_OPTIONS;
    *p++ = OPTION_TYPE;
    *p++ = 1;
    *p++ = type;
    p = putOption32(p, OPTION_SERVER, NETCARD_RADIO_IP);
    if (type != DHCP_NAK) {
        if (inform == false)
            p = putOption32(p, OPTION_LEASE, DHCP_LEASE_S);
        p = putOption32(p, OPTION_MASK, NETWORK_MASK);
        *p++ = OPTION_MTU;
        *p++ = 2;
        putBe16(p, NETCARD_MTU);
        p += 2;
    }
    *p = OPTION_END;

    return closeUdp(net, answer, IP_BROADCAST, PORT_DHCP_SERVER,
                    PORT_DHCP_CLIENT, DHCP_BYTES);
}

static size_t answerPing(struct netcard *net, const uint8_t *icmp,
                         const size_t len, const uint32_t src, uint8_t *answer)
{
    if ((len < ICMP_HEADER) || (icmp[0] != ICMP_ECHO))
        return 0;

    uint8_t *out = answer + ETH_HEADER + IP_HEADER;
    memcpy(out, icmp, len);
    out[0] = ICMP_ECHO_REPLY;
    putBe16(out + 2, 0);
    putBe16(out + 2, inet_checksum(out, len));

    return closeIp(net, answer, IP_ICMP, src, len);
}

/*
 * Whether an ICMP error may answer a packet (RFC 1122, 3.2.2): not one about
 * a later fragment, about a message other than a ping, or to an address that
 * is not that of one computer.
 */
static bool mayComplain(const uint8_t *packet, const size_t len)
{
    const size_t header = (packet[0] & 0x0F) * 4;
    const uint8_t net = packet[12];

    if ((net == 0) || (net == 127) || (net >= 224))
        return false;
    if ((getBe16(packet + 6) & IP_OFFSET_MASK) != 0)
        return false;

    return (packet[9] != IP_ICMP)
        || ((len > header) && (packet[header] == ICMP_ECHO));
}

/*
 * ICMP error about a packet, RFC 792.
 */
static size_t makeError(struct netcard *net, const uint8_t *packet,
                        const size_t len, const uint8_t type,
                        const uint8_t code, uint8_t *out)
{
    if ((mayComplain(packet, len) == false) || (net->errors >= NETCARD_ERRORS))
        return 0;
    net->errors++;

    // The header and 8 bytes of the packet follow
    size_t quoted = ((packet[0] & 0x0F) * 4) + 8;
    if (quoted > len)
        quoted = len;

    uint8_t *icmp = out + ETH_HEADER + IP_HEADER;
    memset(icmp, 0x00, ICMP_HEADER);
    icmp[0] = type;
    icmp[1] = code;
    if ((type == ICMP_UNREACHABLE) && (code == NETCARD_TOO_BIG))
        putBe16(icmp + 6, NETCARD_MTU); // RFC 1191
    memcpy(icmp + ICMP_HEADER, packet, quoted);
    putBe16(icmp + 2, inet_checksum(icmp, ICMP_HEADER + quoted));

    return closeIp(net, out, IP_ICMP, getBe32(packet + 12),
                   ICMP_HEADER + quoted);
}

/*
 * Bytes of the payload of a UDP datagram, -1 if it is not a valid one. The
 * checksum covers the addresses too (RFC 768); 0 is none.
 */
static int udpLength(const uint8_t *ip, const uint8_t *udp, const size_t size)
{
    if (size < UDP_HEADER)
        return -1;

    const size_t len = getBe16(udp + 4);
    if ((len < UDP_HEADER) || (len > size))
        return -1;

    if (getBe16(udp + 6) != 0) {
        const uint8_t rest[] = { 0, IP_UDP, udp[4], udp[5] };
        uint32_t sum = inet_sum(0, ip + 12, 8);
        sum = inet_sum(sum, rest, sizeof(rest));
        if (inet_fold(inet_sum(sum, udp, len)) != 0)
            return -1;
    }

    return len - UDP_HEADER;
}

/*
 * A packet for a service: from the PC itself only, but for the host link,
 * which has its password. A network behind the PC gets no answer.
 */
static void forService(const struct netcard *net, const uint8_t *ip,
                       const uint8_t *payload, const size_t len,
                       struct netcardResult *result)
{
    result->srcIp = getBe32(ip + 12);
    result->data = payload;
    result->len = len;
    const bool fromPc = (result->srcIp == pcIp(net));

    if (ip[9] == IP_TCP) {
        if (fromPc)
            result->action = NETCARD_TCP;
        return;
    }

    const int size = udpLength(ip, payload, len);
    if (size < 0)
        return;

    result->srcPort = getBe16(payload);
    result->dstPort = getBe16(payload + 2);
    result->data = payload + UDP_HEADER;
    result->len = size;
    if (fromPc || (result->dstPort == NETCARD_HOSTLINK_PORT))
        result->action = NETCARD_UDP;
}

/*
 * A packet to the radio itself, or a broadcast.
 */
static struct netcardResult forUs(struct netcard *net, const uint8_t *ip,
                                  const size_t len, uint8_t *answer)
{
    struct netcardResult result = {
        .action = NETCARD_DROP,
        .packet = ip,
        .packetLen = len,
    };
    const size_t header = (ip[0] & 0x0F) * 4;
    const uint8_t *payload = ip + header;
    const size_t size = len - header;
    size_t answerLen = 0;

    if ((getBe16(ip + 6) & IP_FRAGMENT_MASK) != 0)
        return result;

    if ((ip[9] == IP_UDP) && (udpLength(ip, payload, size) >= 0)
        && (getBe16(payload + 2) == PORT_DHCP_SERVER)) {
        answerLen = answerDhcp(net, payload + UDP_HEADER,
                               udpLength(ip, payload, size), answer);
    } else if (getBe32(ip + 16) == NETCARD_RADIO_IP) {
        if (ip[9] == IP_ICMP)
            answerLen = answerPing(net, payload, size, getBe32(ip + 12),
                                   answer);
        else if ((ip[9] == IP_UDP) || (ip[9] == IP_TCP))
            forService(net, ip, payload, size, &result);
        else
            answerLen = netcard_refuse(net, ip, len, NETCARD_NO_PROTOCOL,
                                       answer);
    }

    if (answerLen != 0) {
        result.action = NETCARD_REPLY;
        result.len = answerLen;
    }
    return result;
}

void netcard_tick(struct netcard *net, const uint32_t now)
{
    if ((now - net->errorTime) >= ERROR_PERIOD_MS) {
        net->errorTime = now;
        net->errors = 0;
    }
}

void netcard_init(struct netcard *net, const uint32_t ownId,
                  const uint8_t *radioMac)
{
    memset(net, 0x00, sizeof(*net));
    memset(net->pcMac, 0xFF, sizeof(net->pcMac));
    memcpy(net->radioMac, radioMac, sizeof(net->radioMac));
    net->ownId = (ownId <= NETCARD_ID_MAX) ? ownId : 0;
}

struct netcardResult netcard_fromPc(struct netcard *net, const uint8_t *frame,
                                    const size_t len, uint8_t *answer)
{
    struct netcardResult result = { .action = NETCARD_DROP };

    if ((len < ETH_HEADER) || (len > NETCARD_FRAME_MAX))
        return result;

    const uint8_t *data = frame + ETH_HEADER;
    memcpy(net->pcMac, frame + 6, NETCARD_MAC_BYTES);

    if (getBe16(frame + 12) == ETHER_ARP) {
        result.len = answerArp(net, data, len - ETH_HEADER, answer);
        if (result.len != 0)
            result.action = NETCARD_REPLY;
        return result;
    }

    if (getBe16(frame + 12) != ETHER_IPV4)
        return result;

    const size_t size = ipLength(data, len - ETH_HEADER);
    if (size == 0)
        return result;

    const uint32_t dst = getBe32(data + 16);
    if ((dst == NETCARD_RADIO_IP) || (dst == IP_BROADCAST))
        return forUs(net, data, size, answer);

    // Only from our own address, and never a broadcast or a talkgroup
    if ((net->ownId == 0) || (getBe32(data + 12) != pcIp(net))
        || (isOtherRadio(net, dst) == false))
        return result;

    if (data[8] <= 1) {
        result.len = makeError(net, data, size, ICMP_TIME_EXCEEDED, 0, answer);
        if (result.len != 0)
            result.action = NETCARD_REPLY;
        return result;
    }

    // Headers with options are not worth splitting right
    const bool whole = ((getBe16(data + 6) & IP_DONT_FRAGMENT) != 0)
                    || (data[0] != IP_PLAIN_HEADER);
    if ((size > NETCARD_MTU) && whole) {
        result.len = netcard_refuse(net, data, size, NETCARD_TOO_BIG, answer);
        if (result.len != 0)
            result.action = NETCARD_REPLY;
        return result;
    }

    result.action = NETCARD_SEND;
    result.data = data;
    result.len = size;
    result.dst = dst & ~NETWORK_MASK;
    return result;
}

/*
 * The packet passes a router, RFC 1812, 5.3.1.
 */
static void passOn(uint8_t *packet)
{
    packet[8]--;
    putBe16(packet + 10, 0);
    putBe16(packet + 10, inet_checksum(packet, (packet[0] & 0x0F) * 4));
}

size_t netcard_fragment(const uint8_t *packet, const size_t len,
                        const size_t index, uint8_t *out)
{
    if (len <= NETCARD_MTU) {
        if (index != 0)
            return 0;
        if (out != NULL) {
            memcpy(out, packet, len);
            passOn(out);
        }
        return len;
    }

    const size_t start = index * FRAGMENT_DATA;
    const size_t payload = len - IP_HEADER;
    if (start >= payload)
        return 0;

    const bool last = (payload - start) <= FRAGMENT_DATA;
    const size_t size = last ? (payload - start) : FRAGMENT_DATA;
    if (out == NULL)
        return IP_HEADER + size;

    // The packet may be a fragment itself: its offset and flag add up
    uint16_t field = getBe16(packet + 6) + (start / 8);
    if (last == false)
        field |= IP_MORE_FRAGMENTS;

    memcpy(out, packet, IP_HEADER);
    memcpy(out + IP_HEADER, packet + IP_HEADER + start, size);
    putBe16(out + 2, IP_HEADER + size);
    putBe16(out + 6, field);
    passOn(out);
    return IP_HEADER + size;
}

size_t netcard_refuse(struct netcard *net, const uint8_t *packet,
                      const size_t len, const enum netcardRefusal why,
                      uint8_t *out)
{
    return makeError(net, packet, len, ICMP_UNREACHABLE, why, out);
}

size_t netcard_fromRadio(struct netcard *net, const uint8_t *packet,
                         const size_t len, uint8_t *out)
{
    const size_t size = ipLength(packet, len);

    if ((size == 0) || (size > (NETCARD_FRAME_MAX - ETH_HEADER))
        || (isOtherRadio(net, getBe32(packet + 12)) == false))
        return 0;

    memcpy(out + ETH_HEADER, packet, size);
    return closeFrame(net, out, ETHER_IPV4, ETH_HEADER + size);
}

size_t netcard_udp(struct netcard *net, uint8_t *out, const uint32_t dstIp,
                   const uint16_t dstPort, const uint16_t srcPort,
                   const size_t len)
{
    return closeUdp(net, out, dstIp, srcPort, dstPort, len);
}

size_t netcard_tcp(struct netcard *net, uint8_t *out, const uint32_t dstIp,
                   const size_t len)
{
    return (len > 0) ? closeIp(net, out, IP_TCP, dstIp, len) : 0;
}

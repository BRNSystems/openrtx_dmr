/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_address.h"
#include "core/netcard.h"
#include "core/settings.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define ID_MASK 0x00FFFFFFU
#define ID_NETWORK 0x0C000000U      ///< 12.0.0.0/8, radio N is 12.N.
#define ID_PC 0x0CFFFF02U           ///< 12.255.255.2, without an own ID.
#define PRIVATE_NETWORK 0x0AB80000U ///< 10.184.0.0/16.
#define PRIVATE_MASK 0xFFFF0000U
#define PRIVATE_RADIO 0x0AB8FF01U   ///< 10.184.255.1
#define PRIVATE_PC 0x0AB8FF02U
#define PREFIX_DEFAULT 24
#define PREFIX_MIN 8
#define PREFIX_MAX 29
#define LEARNT 8                    ///< Stations heard of other countries.

#define IP_HEADER 20
#define IP_OFFSET_MASK 0x1FFF
#define ICMP_HEADER 8

enum ipField {
    IP_FRAGMENT = 6,
    IP_PROTOCOL = 9,
    IP_CHECKSUM = 10,
    IP_SRC = 12,
    IP_DST = 16,
};

enum ipProtocol {
    PROTO_ICMP = 1,
    PROTO_TCP = 6,
    PROTO_UDP = 17,
};

/// ICMP messages with a packet inside, RFC 792.
enum icmpError {
    ICMP_UNREACHABLE = 3,
    ICMP_TIME_EXCEEDED = 11,
    ICMP_PARAMETER = 12,
};

struct netHost {
    uint32_t ip;
    uint32_t id;
};

static struct netHost *hosts; ///< NULL without a list.
static uint32_t ownId;
static uint32_t pcIp = ID_PC;
static uint32_t radioIp = NETCARD_RADIO_IP;
static uint32_t mask = ~ID_MASK;
static uint32_t learnt[LEARNT]; ///< IDs whose address does not tell them.
static uint8_t hostCount;
static uint8_t learntNext;
static uint8_t mode = NET_ADDRESS_ID; ///< enum netAddressing.

static uint16_t get16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)get16(p) << 16) | get16(p + 2);
}

static void put16(uint8_t *p, const uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value & 0xFF;
}

static void put32(uint8_t *p, const uint32_t value)
{
    put16(p, value >> 16);
    put16(p + 2, value & 0xFFFF);
}

const char *netAddress_read(const char *text, uint32_t *ip)
{
    uint32_t value = 0;

    for (int part = 0; part < 4; part++) {
        unsigned int byte = 0;

        if ((part > 0) && (*text++ != '.'))
            return NULL;
        if ((*text < '0') || (*text > '9'))
            return NULL;
        while ((*text >= '0') && (*text <= '9')) {
            byte = (byte * 10) + (*text++ - '0');
            if (byte > UINT8_MAX)
                return NULL;
        }
        value = (value << 8) | byte;
    }

    *ip = value;
    return text;
}

bool netAddress_parse(const char *text, uint32_t *ip, uint32_t *netMask)
{
    unsigned int prefix = PREFIX_DEFAULT;
    uint32_t value;

    text = netAddress_read(text, &value);
    if (text == NULL)
        return false;
    if (*text == '/') {
        text++;
        for (prefix = 0; (*text >= '0') && (*text <= '9'); text++) {
            prefix = (prefix * 10) + (*text - '0');
            if (prefix > PREFIX_MAX)
                return false;
        }
    }
    if ((*text != '\0') || (prefix < PREFIX_MIN))
        return false;

    // Not a network, a broadcast, this computer or a group
    const uint32_t rest = UINT32_MAX >> prefix;
    const uint8_t first = value >> 24;
    if (((value & rest) == 0) || ((value & rest) == rest) || (first == 0)
        || (first == 127) || (first >= 224))
        return false;

    *ip = value;
    *netMask = ~rest;
    return true;
}

uint8_t netAddress_calculate(const uint8_t wanted, const char *own,
                             const uint32_t id, struct netAddresses *to)
{
    const bool isOwn = (wanted == NET_ADDRESS_OWN)
                    && netAddress_parse(own, &to->pc, &to->mask);

    if (isOwn) {
        // The last address of the network, or the one before
        to->radio = (to->pc | ~to->mask) - 1;
        if (to->radio == to->pc)
            to->radio--;
        return NET_ADDRESS_OWN;
    }

    if (wanted == NET_ADDRESS_ID) {
        to->mask = ~ID_MASK;
        to->radio = NETCARD_RADIO_IP;
        to->pc = (id != 0) ? NETCARD_IP(id) : ID_PC;
        return NET_ADDRESS_ID;
    }

    to->mask = PRIVATE_MASK;
    to->radio = PRIVATE_RADIO;
    to->pc = PRIVATE_NETWORK | (id & ~PRIVATE_MASK);
    if ((id == 0) || (to->pc == to->radio) || (to->pc == PRIVATE_NETWORK)
        || (to->pc == (PRIVATE_NETWORK | ~PRIVATE_MASK)))
        to->pc = PRIVATE_PC;
    return NET_ADDRESS_PRIVATE;
}

void netAddress_set(const uint8_t newMode, const char *own, const uint32_t id)
{
    struct netAddresses fresh;

    free(hosts);
    hosts = NULL;
    hostCount = 0;
    learntNext = 0;
    memset(learnt, 0x00, sizeof(learnt));

    ownId = id;
    mode = netAddress_calculate(newMode, own, id, &fresh);
    pcIp = fresh.pc;
    radioIp = fresh.radio;
    mask = fresh.mask;
}

/*
 * One line of the list, ended by a NUL.
 */
static void addHost(const char *line)
{
    uint32_t ip;

    while ((*line == ' ') || (*line == '\t'))
        line++;
    line = netAddress_read(line, &ip);
    if ((line == NULL) || ((*line != ' ') && (*line != '\t')))
        return;

    const unsigned long id = strtoul(line, NULL, 10);
    if ((id == 0) || (id > NETCARD_ID_MAX) || (hostCount >= NET_ADDRESS_HOSTS))
        return;

    hosts[hostCount].ip = ip;
    hosts[hostCount].id = id;
    hostCount++;
}

int netAddress_addHosts(const char *text, const size_t len)
{
    char line[40];
    size_t used = 0;

    if (hosts == NULL)
        hosts = (struct netHost *)calloc(NET_ADDRESS_HOSTS, sizeof(*hosts));
    if (hosts == NULL)
        return -ENOMEM;

    for (size_t i = 0; i <= len; i++) {
        if ((i == len) || (text[i] == '\n') || (text[i] == '\r')) {
            line[used] = '\0';
            addHost(line);
            used = 0;
        } else if (used < (sizeof(line) - 1)) {
            line[used++] = text[i];
        }
    }

    return hostCount;
}

uint32_t netAddress_pc(void)
{
    return pcIp;
}

uint32_t netAddress_radio(void)
{
    return radioIp;
}

uint32_t netAddress_mask(void)
{
    return mask;
}

/*
 * Remember a station whose address leaves out a part of its ID that is not
 * as in the own one.
 */
static void learn(const uint32_t id)
{
    for (size_t i = 0; i < LEARNT; i++) {
        if (learnt[i] == id)
            return;
    }

    learnt[learntNext] = id;
    learntNext = (learntNext + 1) % LEARNT;
}

uint32_t netAddress_ofId(const uint32_t id)
{
    if ((id == ownId) && (id != 0))
        return pcIp;
    for (size_t i = 0; i < hostCount; i++) {
        if (hosts[i].id == id)
            return hosts[i].ip;
    }
    if (mode != NET_ADDRESS_PRIVATE)
        return NETCARD_IP(id);

    const uint32_t ip = PRIVATE_NETWORK | (id & ~PRIVATE_MASK);
    if ((ip == pcIp) || (ip == radioIp))
        return NETCARD_IP(id);
    if ((id & PRIVATE_MASK) != (ownId & PRIVATE_MASK))
        learn(id);
    return ip;
}

uint32_t netAddress_toId(const uint32_t ip)
{
    if (ip == pcIp)
        return ownId;
    if (ip == radioIp)
        return 0;
    for (size_t i = 0; i < hostCount; i++) {
        if (hosts[i].ip == ip)
            return hosts[i].id;
    }
    if ((ip & ~ID_MASK) == ID_NETWORK) {
        const uint32_t id = ip & ID_MASK;
        return (id <= NETCARD_ID_MAX) ? id : 0;
    }

    const uint32_t low = ip & ~PRIVATE_MASK;
    if ((mode != NET_ADDRESS_PRIVATE) || ((ip & PRIVATE_MASK) != PRIVATE_NETWORK)
        || (low == 0) || (low == ~PRIVATE_MASK))
        return 0;
    for (size_t i = 0; i < LEARNT; i++) {
        if ((learnt[i] & ~PRIVATE_MASK) == low)
            return learnt[i];
    }
    return (ownId & PRIVATE_MASK) | low;
}

bool netAddress_isOwn(const uint32_t ip, const uint32_t id, const char *own)
{
    uint32_t ownIp;
    uint32_t ownMask;

    return (ip == NETCARD_IP(id))
        || (ip == (PRIVATE_NETWORK | (id & ~PRIVATE_MASK)))
        || (netAddress_parse(own, &ownIp, &ownMask) && (ip == ownIp));
}

static uint32_t toCable(const uint32_t ip)
{
    return ((ip & ~ID_MASK) == ID_NETWORK) ? netAddress_ofId(ip & ID_MASK) : ip;
}

static uint32_t toAir(const uint32_t ip)
{
    const uint32_t id = netAddress_toId(ip);

    return (id != 0) ? NETCARD_IP(id) : ip;
}

/*
 * Correct a checksum for a changed address, RFC 1624.
 */
static void adjust(uint8_t *sum, const uint32_t old, const uint32_t new)
{
    uint32_t s = (uint16_t)~get16(sum);

    s += (uint16_t)~(old >> 16);
    s += (uint16_t)~old;
    s += new >> 16;
    s += new & 0xFFFF;
    s = (s >> 16) + (s & 0xFFFF);
    s = (s >> 16) + (s & 0xFFFF);
    put16(sum, ~s);
}

/*
 * Change the address at a place in the header.
 *
 * @param sum: a checksum over the address besides that of the header, or
 * NULL.
 */
static void change(uint8_t *ip, const enum ipField at, uint8_t *sum,
                   uint32_t (*convert)(const uint32_t))
{
    const uint32_t old = get32(ip + at);
    const uint32_t new = convert(old);

    put32(ip + at, new);
    adjust(ip + IP_CHECKSUM, old, new);
    if (sum != NULL)
        adjust(sum, old, new);
}

/*
 * The checksum of TCP or UDP in a packet, NULL if it has none.
 */
static uint8_t *transportSum(uint8_t *ip, const size_t header, const size_t len)
{
    const bool tcp = (ip[IP_PROTOCOL] == PROTO_TCP);
    const size_t at = header + (tcp ? 16 : 6);

    if ((tcp == false) && (ip[IP_PROTOCOL] != PROTO_UDP))
        return NULL;
    if ((len < (at + 2)) || (!tcp && (get16(ip + at) == 0)))
        return NULL;

    return ip + at;
}

static void convertPacket(uint8_t *ip, const size_t len,
                          uint32_t (*convert)(const uint32_t))
{
    const size_t header = (ip[0] & 0x0F) * 4;
    const bool first = (get16(ip + IP_FRAGMENT) & IP_OFFSET_MASK) == 0;
    uint8_t *sum = first ? transportSum(ip, header, len) : NULL;

    if (mode == NET_ADDRESS_ID)
        return;

    change(ip, IP_SRC, sum, convert);
    change(ip, IP_DST, sum, convert);
    // 0 would be no checksum
    if ((sum != NULL) && (ip[IP_PROTOCOL] == PROTO_UDP) && (get16(sum) == 0))
        put16(sum, UINT16_MAX);

    if (!first || (ip[IP_PROTOCOL] != PROTO_ICMP)
        || (len < (header + ICMP_HEADER + IP_HEADER)))
        return;

    // The checksum of the packet inside makes up for its new addresses, so
    // that of the message stays right
    const uint8_t type = ip[header];
    uint8_t *inside = ip + header + ICMP_HEADER;
    if ((type == ICMP_UNREACHABLE) || (type == ICMP_TIME_EXCEEDED)
        || (type == ICMP_PARAMETER)) {
        change(inside, IP_SRC, NULL, convert);
        change(inside, IP_DST, NULL, convert);
    }
}

void netAddress_toCable(uint8_t *packet, const size_t len)
{
    convertPacket(packet, len, toCable);
}

void netAddress_toAir(uint8_t *packet, const size_t len)
{
    convertPacket(packet, len, toAir);
}

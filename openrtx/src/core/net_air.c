/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_air.h"
#include "core/cps.h"
#include "core/dmr_net.h"
#include "core/inet.h"
#include "core/memory_profiling.h"
#include "core/msg_contacts.h"
#include "core/net_hostlink.h"
#include "core/net_services.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/script_guard.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "interfaces/platform.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define RX_PACKETS 2           ///< Received ones that wait: M17 sends several.
#define TX_MAX_AGE_MS 8000     ///< A packet waits this long for the channel.
#define TX_START_MS 2000       ///< From taking a packet to its transmission.
#define ERROR_INTERVAL_MS 5000 ///< Between two refusals.
#define KNOWN_MS 60000         ///< How long a look at the contacts holds.
#define FREE_HEAP_MIN 12288    ///< Needed to start: most stays for the mode.
#define STATION_MAX 0xFFFFFF

#define IP_HEADER 20
#define IP_VERSION_IHL 0x45 ///< Version 4, header without options.
#define IP_TTL 64
#define IP_FRAGMENT_MASK 0x3FFF ///< More fragments, and the offset.
#define UDP_HEADER 8
#define ICMP_HEADER 8
#define ICMP_QUOTED 8 ///< Bytes of a refused packet after its header.
#define ICMP_UNREACHABLE 3

/// RFC 791, 3.1.
enum ipOffset {
    IP_LENGTH = 2,
    IP_FRAGMENT = 6,
    IP_TTL_AT = 8,
    IP_PROTO = 9,
    IP_CHECKSUM = 10,
    IP_SRC = 12,
    IP_DST = 16,
};

enum ipProtocol {
    PROTO_ICMP = 1,
    PROTO_TCP = 6,
    PROTO_UDP = 17,
};

/// Codes of ICMP_UNREACHABLE, RFC 792.
enum refusal {
    NO_PROTOCOL = 2,
    NO_PORT = 3,
};

enum txState {
    TX_FREE = 0,
    TX_WAITING, ///< For a quiet channel.
    TX_TAKEN,   ///< By the rtx thread.
};

/**
 * The memory while there are services by radio.
 */
struct netAir {
    uint32_t txAt;    ///< When the packet in out was made.
    uint32_t takenAt; ///< And when it was taken.
    uint32_t errorAt; ///< Last refusal, 0: none.
    uint32_t knownAt; ///< Last look at the contacts.
    uint32_t knownId; ///< For whom, 0: none yet.
    freq_t freq;      ///< TX frequency when a packet was last heard.
    uint8_t mode;     ///< Operating mode the memory was got in.
    uint8_t rxRd;
    uint8_t rxCount;
    uint8_t tx;   ///< enum txState.
    bool isKnown; ///< knownId is in the contacts.
    bool started; ///< The transmission of the packet taken was seen.
    bool moved;   ///< Heard on another channel: start afresh.
    struct dmrDataPacket rx[RX_PACKETS];
    struct dmrDataPacket out;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct scriptAirtime airtime; ///< Under the mutex. Outlives air.
static struct netAir *air; ///< Under the mutex; the host link thread frees it.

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
    put16(p + 2, value & UINT16_MAX);
}

/*
 * Time on the air
 */

static void getLimits(struct scriptTxLimits *limits)
{
    limits->enabled = true;
    limits->low = 0;
    limits->high = UINT32_MAX;
    limits->longest = scriptGuard_longest(state.settings.netAirTime);
    limits->share = scriptGuard_share(state.settings.netAirShare);
}

/*
 * Under the mutex.
 */
static bool claim(const uint32_t now)
{
    static const struct scriptTxRadio radio = { .busy = false };
    struct scriptTxLimits limits;

    getLimits(&limits);
    if (scriptGuard_transmit(&airtime, &limits, &radio, now) != 0)
        return false;

    // It starts at once: what comes later is the user's
    airtime.until = now + TX_START_MS;
    return true;
}

static void watch(const uint32_t now)
{
    const uint32_t freq = rtx_isTransmitting() ? rtx_getTxFrequency() : 0;
    const bool ptt = platform_getPttStatus();
    struct scriptTxLimits limits;

    getLimits(&limits);
    pthread_mutex_lock(&mutex);
    const bool wasRunning = airtime.running;
    scriptGuard_watch(&airtime, &limits, freq, ptt, now);
    // A packet that fitted into the share goes out whole: half is of no use
    const bool stop = airtime.running
                   && ((now - airtime.start) >= limits.longest);
    if (wasRunning && !airtime.running)
        airtime.owned = false;
    if ((air != NULL) && (air->tx == TX_TAKEN) && airtime.running)
        air->started = true;
    pthread_mutex_unlock(&mutex);

    if (stop)
        rtx_stopTx();
}

bool netAir_claim(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const bool ok = claim(now);
    pthread_mutex_unlock(&mutex);

    return ok;
}

/*
 * rtx thread
 */

void netAir_rx(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    if ((air == NULL) || pkt->group || (pkt->dst != ownId)
        || (pkt->src == ownId) || (pkt->src == 0) || (pkt->sap != DMR_SAP_IP)
        || (pkt->len > DMR_DATA_MTU))
        return;

    pthread_mutex_lock(&mutex);
    if ((air != NULL) && (air->rxCount < RX_PACKETS)) {
        const freq_t freq = rtx_getTxFrequency();

        if ((air->freq != 0) && (air->freq != freq))
            air->moved = true;
        air->freq = freq;
        air->rx[(air->rxRd + air->rxCount) % RX_PACKETS] = *pkt;
        air->rxCount++;
    }
    pthread_mutex_unlock(&mutex);
}

bool netAir_waiting(void)
{
    pthread_mutex_lock(&mutex);
    const bool waiting = (air != NULL) && (air->tx == TX_WAITING);
    pthread_mutex_unlock(&mutex);

    return waiting;
}

bool netAir_takeTx(struct dmrDataPacket *pkt, const uint32_t now)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if ((air != NULL) && (air->tx == TX_WAITING) && (dmrNet_check() == 0)) {
        // Only where it was asked, not where a scan or dual watch is now
        taken = (rtx_getTxFrequency() == air->freq) && claim(now);
        if (taken)
            *pkt = air->out;
        // Refused, it is lost as on a bad channel: TCP comes again later
        air->tx = TX_TAKEN;
        air->takenAt = now;
        air->started = false;
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

/*
 * Host link thread. A packet in rx stays where it is until it is counted
 * off, and out is ours while it is free: no lock for either.
 */

static bool isWanted(void)
{
    const uint32_t id = state.settings.dmr_id;

    return (state.settings.netAir != 0)
        && (state.settings.netServices != NET_SERVICES_OFF)
        && (netbridge_active() == false) && rtx_carriesIp(state.channel.mode)
        && (id != 0) && (id <= STATION_MAX);
}

static void release(void)
{
    struct netAir *old = air;

    pthread_mutex_lock(&mutex);
    air = NULL;
    pthread_mutex_unlock(&mutex);
    free(old);
}

static void start(void)
{
    // 0 on a computer, where nobody counts
    if ((getHeapSize() != 0) && (getCurrentFreeHeap() < FREE_HEAP_MIN))
        return;

    struct netAir *fresh = (struct netAir *)calloc(1, sizeof(*fresh));
    if (fresh == NULL)
        return;
    fresh->mode = state.channel.mode;

    pthread_mutex_lock(&mutex);
    air = fresh;
    pthread_mutex_unlock(&mutex);
}

static bool inCodeplug(const uint32_t id)
{
    contact_t contact;
    bool found = false;

    pthread_mutex_lock(&state_mutex);
    for (uint16_t i = 0; !found && (cps_readContact(&contact, i) == 0); i++)
        found = rtx_isDmrMode(contact.mode) && (contact.info.dmr.id == id);
    pthread_mutex_unlock(&state_mutex);

    return found;
}

static bool inMessenger(const uint32_t id)
{
    struct msgContacts list;
    bool found = false;

    // A list that could not be read has its memory all the same
    if (msgContacts_load(&list, NULL) != 0)
        list.count = 0;
    for (size_t i = 0; !found && (i < list.count); i++) {
        const struct msgContact *c = &list.contact[i];
        const bool isDmr = (c->transport == SMS_TRANSPORT_DMR)
                        || (c->transport == SMS_TRANSPORT_DMR_STANDARD)
                        || (c->transport == SMS_TRANSPORT_DMR_ETSI);
        found = isDmr && (strtoul(c->address, NULL, 10) == id);
    }
    msgContacts_free(&list);

    return found;
}

/*
 * Whether a station is answered: anyone, or with the setting a contact.
 */
static bool isKnown(const uint32_t id, const uint32_t now)
{
    if (state.settings.netAirKnown == 0)
        return true;

    if ((air->knownId != id) || ((now - air->knownAt) >= KNOWN_MS)) {
        air->isKnown = inCodeplug(id) || inMessenger(id);
        air->knownId = id;
        air->knownAt = now;
    }

    return air->isKnown;
}

/*
 * Complete the packet in out, whose payload is in place, and let it wait for
 * the channel.
 */
static void sendIp(const uint32_t dst, const uint8_t protocol, const size_t len,
                   const uint32_t now)
{
    struct dmrDataPacket *pkt = &air->out;
    uint8_t *ip = pkt->data;

    pkt->src = state.settings.dmr_id;
    pkt->dst = dst & STATION_MAX;
    pkt->len = IP_HEADER + len;
    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->format = DMR_DATA_UNCONFIRMED;
    pkt->rate = DMR_DATA_RATE12;
    pkt->reply = true;

    memset(ip, 0x00, IP_HEADER);
    ip[0] = IP_VERSION_IHL;
    put16(ip + IP_LENGTH, pkt->len);
    ip[IP_TTL_AT] = IP_TTL;
    ip[IP_PROTO] = protocol;
    put32(ip + IP_SRC, NETCARD_IP(pkt->src));
    put32(ip + IP_DST, dst);
    put16(ip + IP_CHECKSUM, inet_checksum(ip, IP_HEADER));

    pthread_mutex_lock(&mutex);
    air->txAt = now;
    air->tx = TX_WAITING;
    pthread_mutex_unlock(&mutex);
}

/*
 * Length of an IP packet to this radio from the station that sent it, whole
 * and in one piece, else 0. A gateway that speaks for others is not known.
 */
static size_t checkIp(const struct dmrDataPacket *pkt)
{
    const uint8_t *ip = pkt->data;

    if ((pkt->len < IP_HEADER) || (ip[0] != IP_VERSION_IHL)
        || (inet_checksum(ip, IP_HEADER) != 0))
        return 0;

    // Padding may follow the packet
    const size_t len = get16(ip + IP_LENGTH);
    if ((len < IP_HEADER) || (len > pkt->len)
        || ((get16(ip + IP_FRAGMENT) & IP_FRAGMENT_MASK) != 0)
        || (get32(ip + IP_SRC) != NETCARD_IP(pkt->src))
        || (get32(ip + IP_DST) != NETCARD_IP(state.settings.dmr_id)))
        return 0;

    return len;
}

/*
 * ICMP error about a packet, RFC 792: only with the setting, and seldom.
 */
static void refuse(const uint8_t *ip, const size_t len, const uint8_t code,
                   const uint32_t now)
{
    uint8_t *icmp = air->out.data + IP_HEADER;
    const bool soon = (air->errorAt != 0)
                   && ((now - air->errorAt) < ERROR_INTERVAL_MS);
    size_t quoted = IP_HEADER + ICMP_QUOTED;

    if ((state.settings.netAirErrors == 0) || soon)
        return;
    air->errorAt = (now != 0) ? now : 1;
    if (quoted > len)
        quoted = len;

    memset(icmp, 0x00, ICMP_HEADER);
    icmp[0] = ICMP_UNREACHABLE;
    icmp[1] = code;
    memcpy(icmp + ICMP_HEADER, ip, quoted);
    put16(icmp + 2, inet_checksum(icmp, ICMP_HEADER + quoted));
    sendIp(get32(ip + IP_SRC), PROTO_ICMP, ICMP_HEADER + quoted, now);
}

/*
 * Checksum of a UDP datagram with the addresses, RFC 768; 0 if it is right.
 */
static uint16_t udpChecksum(const uint32_t ipA, const uint32_t ipB,
                            const uint8_t *udp, const size_t len)
{
    uint8_t pseudo[12] = { 0 };

    put32(pseudo, ipA);
    put32(pseudo + 4, ipB);
    pseudo[9] = PROTO_UDP;
    put16(pseudo + 10, len);
    return inet_fold(inet_sum(inet_sum(0, pseudo, sizeof(pseudo)), udp, len));
}

/*
 * Complete a UDP datagram in out, whose payload is in place.
 */
static void sendUdp(const uint32_t dst, const uint16_t dstPort,
                    const uint16_t srcPort, const size_t len,
                    const uint32_t now)
{
    uint8_t *udp = air->out.data + IP_HEADER;
    const size_t total = UDP_HEADER + len;

    put16(udp, srcPort);
    put16(udp + 2, dstPort);
    put16(udp + 4, total);
    put16(udp + 6, 0);
    const uint16_t sum = udpChecksum(NETCARD_IP(state.settings.dmr_id), dst,
                                     udp, total);
    put16(udp + 6, (sum != 0) ? sum : UINT16_MAX);
    sendIp(dst, PROTO_UDP, total, now);
}

static void handleUdp(const uint8_t *ip, const size_t size, const uint32_t now)
{
    const uint8_t *udp = ip + IP_HEADER;
    uint8_t *out = air->out.data + IP_HEADER + UDP_HEADER;
    const uint32_t src = get32(ip + IP_SRC);
    const uint32_t own = get32(ip + IP_DST);

    if (size < (IP_HEADER + UDP_HEADER))
        return;
    const size_t len = get16(udp + 4);
    if ((len < UDP_HEADER) || (len > (size - IP_HEADER))
        || ((get16(udp + 6) != 0) && (udpChecksum(src, own, udp, len) != 0)))
        return;

    const struct netHostlinkPeer from = { .ip = src, .port = get16(udp) };
    const uint16_t port = get16(udp + 2);
    const uint8_t *data = udp + UDP_HEADER;
    int answer;

    if ((port == NETCARD_HOSTLINK_PORT) && netHostlink_active(true))
        answer = netHostlink_input(&from, data, len - UDP_HEADER, now, out);
    else
        answer = netServices_udp(NET_LINK_AIR, from.port, port, data,
                                 len - UDP_HEADER, out);
    if (answer < 0)
        refuse(ip, size, NO_PORT, now);
    else if (answer > 0)
        sendUdp(src, from.port, port, answer, now);
}

static void handleTcp(const uint8_t *ip, const size_t len, const uint32_t now)
{
    const uint32_t src = get32(ip + IP_SRC);
    const size_t reset = netServices_tcp(src, ip + IP_HEADER, len - IP_HEADER,
                                         now, air->out.data + IP_HEADER);

    if ((reset != 0) && (state.settings.netAirErrors != 0))
        sendIp(src, PROTO_TCP, reset, now);
}

/*
 * A received packet. Those of ICMP are for core/dmr_net.h.
 */
static void handle(const struct dmrDataPacket *pkt, const uint32_t now)
{
    const uint8_t *ip = pkt->data;
    const size_t len = checkIp(pkt);

    if ((len == 0) || (isKnown(pkt->src, now) == false))
        return;

    switch (ip[IP_PROTO]) {
        case PROTO_TCP:
            handleTcp(ip, len, now);
            break;
        case PROTO_UDP:
            handleUdp(ip, len, now);
            break;
        case PROTO_ICMP:
            break;
        default:
            refuse(ip, len, NO_PROTOCOL, now);
            break;
    }
}

/*
 * Free the place of the packet that went out, or waited too long. Nobody
 * could be heard meanwhile: the timers rested.
 */
static void endTx(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const bool late = (now - air->takenAt) >= TX_START_MS;
    const bool sent = (air->tx == TX_TAKEN) && !airtime.running
                   && (air->started || late);
    const bool old = (air->tx == TX_WAITING)
                  && ((now - air->txAt) >= TX_MAX_AGE_MS);
    const uint32_t lasted = now - air->txAt;
    if (sent || old)
        air->tx = TX_FREE;
    pthread_mutex_unlock(&mutex);

    if (sent || old)
        netServices_pause(lasted);
}

/*
 * The host link by radio has its own setting, and needs the password.
 */
static void runHostlink(void)
{
    const bool wanted = (air != NULL) && (state.settings.netAirHostlink != 0)
                     && (state.settings.netPassword[0] != '\0');

    if (wanted == netHostlink_active(true))
        return;
    if (wanted == false)
        netHostlink_stop();
    else if ((getHeapSize() == 0) || (getCurrentFreeHeap() >= FREE_HEAP_MIN))
        netHostlink_start(true);
}

static void serve(const uint32_t now)
{
    if (air->tx != TX_FREE)
        endTx(now);

    while ((air->tx == TX_FREE) && (air->rxCount > 0)) {
        handle(&air->rx[air->rxRd], now);
        pthread_mutex_lock(&mutex);
        air->rxRd = (air->rxRd + 1) % RX_PACKETS;
        air->rxCount--;
        pthread_mutex_unlock(&mutex);
    }
    if (air->tx != TX_FREE)
        return;

    struct netHostlinkPeer to = { 0 };
    size_t len = 0;
    if (netHostlink_active(true))
        len = netHostlink_output(now, air->out.data + IP_HEADER + UDP_HEADER,
                                 &to);
    if (len != 0) {
        sendUdp(to.ip, to.port, NETCARD_HOSTLINK_PORT, len, now);
        return;
    }

    uint32_t dst;
    len = netServices_poll(now, air->out.data + IP_HEADER, &dst);
    if (len != 0)
        sendIp(dst, PROTO_TCP, len, now);
}

uint8_t netAir_run(const uint32_t now)
{
    const bool wanted = isWanted();
    const uint8_t other = netbridge_active() ? NET_LINK_USB : NET_LINK_NONE;

    watch(now);
    // Afresh in another mode or channel: the stations there are others
    if ((air != NULL)
        && (!wanted || air->moved || (air->mode != state.channel.mode))) {
        release();
        runHostlink();
        return other;
    }

    if (wanted && (air == NULL))
        start();
    if (air == NULL)
        return other;

    runHostlink();
    serve(now);
    return NET_LINK_AIR;
}

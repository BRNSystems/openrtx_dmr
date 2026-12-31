/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_air.h"
#include "core/cps.h"
#include "core/dmr_net.h"
#include "core/inet.h"
#include "core/ip_packet.h"
#include "core/memory_profiling.h"
#include "core/msg_contacts.h"
#include "core/net_hostlink.h"
#include "core/net_services.h"
#include "core/net_socket.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/remote_status.h"
#include "core/script_guard.h"
#include "core/state.h"
#include "core/utils.h"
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
#define FREE_HEAP_SHARED 8192  ///< As that, once USB Network has its memory.
#define PORT_CLIENTS 1024      ///< Clients ask from here on, RFC 6335.
#define STATION_MAX 0xFFFFFF

#define ICMP_HEADER 8
#define ICMP_QUOTED 8 ///< Bytes of a refused packet after its header.
#define ICMP_UNREACHABLE 3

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
    freq_t outFreq;   ///< TX frequency for the packet in out.
    uint8_t mode;     ///< Operating mode the memory was got in.
    uint8_t rxRd;
    uint8_t rxCount;
    uint8_t tx;   ///< enum txState.
    bool isKnown; ///< knownId is in the contacts.
    bool started; ///< The transmission of the packet taken was seen.
    bool own;     ///< The packet in out is of the user's own connection.
    bool moved;   ///< Heard on another channel: start afresh.
    struct remoteServer remote;
    struct dmrDataPacket rx[RX_PACKETS];
    struct dmrDataPacket out;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct scriptAirtime airtime; ///< Under the mutex. Outlives air.
static struct netAir *air; ///< Under the mutex; the host link thread frees it.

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
 * Whose packets they are
 */

uint32_t netAir_id(void)
{
    const uint32_t own = state.settings.dmr_id;
    const uint32_t second = state.settings.netAirId;

    if ((state.settings.netAirUsb != NET_AIR_USB_SECOND) || (own == 0)
        || (second == 0) || (second > NETCARD_ID_MAX))
        return own;

    return second;
}

bool netAir_isSecond(const uint32_t id)
{
    return (id == netAir_id()) && (id != state.settings.dmr_id);
}

/*
 * The services of core/net_services.h; without them only the remote status.
 */
static bool servicesOn(void)
{
    return (state.settings.netAir != 0) && netServices_isOn();
}

/*
 * Whether the services by radio go on while USB Network is open.
 */
static bool isShared(void)
{
    return (state.settings.netAirUsb == NET_AIR_USB_SERVICES)
        || (netAir_id() != state.settings.dmr_id);
}

/*
 * With NET_AIR_USB_SERVICES and USB Network open: whether a packet to the own
 * ID is for a service of the radio. Everything else is the PC's.
 */
static bool isForService(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    const uint8_t *ip = pkt->data;
    const uint8_t *payload = ip + IP_PACKET_HEADER;
    const size_t len = ipPacket_length(pkt, ownId);

    if ((state.settings.netAirUsb != NET_AIR_USB_SERVICES)
        || (len < (IP_PACKET_HEADER + IP_PACKET_UDP_HEADER)))
        return false;

    const uint16_t port = getBe16(payload + 2);
    if (ip[IP_PACKET_PROTO] == IP_PROTO_TCP)
        return servicesOn() && netServices_serves(NET_LINK_AIR, true, port);
    // A server that answers the PC, as NTP from port 123 to 123
    if ((ip[IP_PACKET_PROTO] != IP_PROTO_UDP)
        || (getBe16(payload) < PORT_CLIENTS))
        return false;
    if (port == REMOTE_STATUS_PORT)
        return state.settings.remoteStatus != REMOTE_STATUS_OFF;

    return servicesOn() && netServices_serves(NET_LINK_AIR, false, port);
}

/*
 * rtx thread
 */

bool netAir_rx(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    const bool toSecond = netAir_isSecond(pkt->dst);

    if (pkt->group || ((pkt->dst != ownId) && !toSecond))
        return false;
    if ((air == NULL) || (pkt->src == ownId) || netAir_isSecond(pkt->src)
        || (pkt->src == 0) || (pkt->sap != DMR_SAP_IP)
        || (pkt->len > DMR_DATA_MTU))
        return toSecond;
    if (!toSecond && netbridge_active() && !isForService(pkt, ownId))
        return false;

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

    return true;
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
        const bool here = (rtx_getTxFrequency() == air->outFreq);
        taken = here && claim(now);
        if (here && air->own)
            netSocket_limited(taken == false);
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

/*
 * Whether anything answers other stations.
 */
static bool answers(void)
{
    return servicesOn()
        || (state.settings.remoteStatus != REMOTE_STATUS_OFF);
}

static bool isWanted(void)
{
    const uint32_t id = state.settings.dmr_id;
    // The last packet of a connection is still to go out after its end
    const bool own = netSocket_uses(NET_LINK_AIR)
                  || ((air != NULL) && air->own && (air->tx != TX_FREE));

    return (answers() || own) && ((netbridge_active() == false) || isShared())
        && rtx_carriesIp(state.channel.mode) && (id != 0)
        && (id <= STATION_MAX);
}

static void release(void)
{
    struct netAir *old = air;

    pthread_mutex_lock(&mutex);
    air = NULL;
    pthread_mutex_unlock(&mutex);
    free(old);
    netSocket_linkDown(NET_LINK_AIR, -ENETDOWN);
}

static void start(void)
{
    const size_t needed = netbridge_active() ? FREE_HEAP_SHARED : FREE_HEAP_MIN;
    struct netAir *fresh = NULL;

    // 0 on a computer, where nobody counts
    if ((getHeapSize() == 0) || (getCurrentFreeHeap() >= needed))
        fresh = (struct netAir *)calloc(1, sizeof(*fresh));
    if (fresh == NULL) {
        netSocket_linkDown(NET_LINK_AIR, -ENOMEM);
        return;
    }
    fresh->mode = state.channel.mode;

    pthread_mutex_lock(&mutex);
    air = fresh;
    pthread_mutex_unlock(&mutex);
}

static bool inCodeplug(const uint32_t id)
{
    contact_t contact;
    bool found = false;

    // The mutex for one contact at a time: a long list takes seconds, and the
    // UI waits for it
    for (uint16_t i = 0; !found; i++) {
        pthread_mutex_lock(&state_mutex);
        const int ret = cps_readContact(&contact, i);
        pthread_mutex_unlock(&state_mutex);
        if (ret != 0)
            break;
        found = rtx_isDmrMode(contact.mode) && (contact.info.dmr.id == id);
    }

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
 * The DMR ID the packet in out comes from.
 */
static uint32_t sender(void)
{
    return air->own ? state.settings.dmr_id : netAir_id();
}

/*
 * Let the packet in out wait for the channel.
 */
static void queueOut(const uint32_t now)
{
    air->out.reply = (air->own == false);

    pthread_mutex_lock(&mutex);
    air->txAt = now;
    if (air->own == false)
        air->outFreq = air->freq;
    air->tx = TX_WAITING;
    pthread_mutex_unlock(&mutex);
}

/*
 * Complete the packet in out, whose payload is in place, and let it wait for
 * the channel.
 */
static void sendIp(const uint32_t dst, const uint8_t protocol, const size_t len,
                   const uint32_t now)
{
    ipPacket_finish(&air->out, sender(), dst, protocol, len);
    queueOut(now);
}

/*
 * ICMP error about a packet, RFC 792: only with the setting, and seldom.
 */
static void refuse(const uint8_t *ip, const size_t len, const uint8_t code,
                   const uint32_t now)
{
    uint8_t *icmp = air->out.data + IP_PACKET_HEADER;
    const bool soon = (air->errorAt != 0)
                   && ((now - air->errorAt) < ERROR_INTERVAL_MS);
    size_t quoted = IP_PACKET_HEADER + ICMP_QUOTED;

    if ((state.settings.netAirErrors == 0) || soon)
        return;
    air->errorAt = (now != 0) ? now : 1;
    if (quoted > len)
        quoted = len;

    memset(icmp, 0x00, ICMP_HEADER);
    icmp[0] = ICMP_UNREACHABLE;
    icmp[1] = code;
    memcpy(icmp + ICMP_HEADER, ip, quoted);
    putBe16(icmp + 2, inet_checksum(icmp, ICMP_HEADER + quoted));
    sendIp(getBe32(ip + IP_PACKET_SRC), IP_PROTO_ICMP, ICMP_HEADER + quoted,
           now);
}

static void sendUdp(const uint32_t dst, const uint16_t dstPort,
                    const uint16_t srcPort, const size_t len,
                    const uint32_t now)
{
    ipPacket_finishUdp(&air->out, sender(), dst, dstPort, srcPort, len);
    queueOut(now);
}

static void handleUdp(const uint8_t *ip, const size_t size, const uint32_t now)
{
    const uint8_t *udp = ip + IP_PACKET_HEADER;
    uint8_t *out = air->out.data + IP_PACKET_HEADER + IP_PACKET_UDP_HEADER;
    const uint32_t src = getBe32(ip + IP_PACKET_SRC);
    const uint8_t *data;
    const int len = ipPacket_udp(ip, size, &data);

    if (len < 0)
        return;

    const struct netHostlinkPeer from = { .ip = src, .port = getBe16(udp) };
    const uint16_t port = getBe16(udp + 2);
    int answer;

    if ((port == REMOTE_STATUS_PORT)
        && (state.settings.remoteStatus != REMOTE_STATUS_OFF))
        answer = remoteStatus_serve(&air->remote, data, len, now, out);
    else if (servicesOn() == false)
        return;
    else if ((port == NETCARD_HOSTLINK_PORT) && netHostlink_active(true))
        answer = netHostlink_input(&from, data, len, now, out);
    else
        answer = netServices_udp(NET_LINK_AIR, from.port, port, data, len, out);
    if (answer < 0)
        refuse(ip, size, NO_PORT, now);
    else if (answer > 0)
        sendUdp(src, from.port, port, answer, now);
}

/*
 * A packet for the connection of the user's own.
 */
static bool handleOwn(const uint8_t *ip, const size_t size, const uint32_t now)
{
    const uint8_t *payload = ip + IP_PACKET_HEADER;
    const uint32_t src = getBe32(ip + IP_PACKET_SRC);
    const uint8_t *data;

    if (ip[IP_PACKET_PROTO] == IP_PROTO_TCP)
        return netSocket_tcp(src, payload, size - IP_PACKET_HEADER, now);
    if (ip[IP_PACKET_PROTO] != IP_PROTO_UDP)
        return false;

    const int len = ipPacket_udp(ip, size, &data);
    return (len >= 0)
        && netSocket_udp(src, getBe16(payload), getBe16(payload + 2), data,
                         len);
}

/*
 * The next packet of that connection.
 */
static bool sendOwn(const uint32_t now)
{
    struct netSocketPacket packet;
    uint8_t *payload = air->out.data + IP_PACKET_HEADER;
    const size_t len = netSocket_poll(NET_LINK_AIR, now, payload, &packet);

    if (len == 0)
        return false;

    // Out is free: the rtx thread does not look at it yet
    air->own = true;
    air->outFreq = packet.freq;
    if (packet.udp) {
        memmove(payload + IP_PACKET_UDP_HEADER, payload, len);
        sendUdp(packet.dst, packet.dstPort, packet.srcPort, len, now);
    } else {
        sendIp(packet.dst, IP_PROTO_TCP, len, now);
    }
    return true;
}

static void handleTcp(const uint8_t *ip, const size_t len, const uint32_t now)
{
    const uint32_t src = getBe32(ip + IP_PACKET_SRC);
    const size_t reset = netServices_tcp(NET_LINK_AIR, src,
                                         ip + IP_PACKET_HEADER,
                                         len - IP_PACKET_HEADER, now,
                                         air->out.data + IP_PACKET_HEADER);

    if ((reset != 0) && (state.settings.netAirErrors != 0))
        sendIp(src, IP_PROTO_TCP, reset, now);
}

/*
 * A received packet. Those of ICMP are for core/dmr_net.h.
 */
static void handle(const struct dmrDataPacket *pkt, const uint32_t now)
{
    const uint8_t *ip = pkt->data;
    const size_t len = ipPacket_length(pkt, pkt->dst);

    // The user's own connections have the own ID, the services maybe another
    if ((len == 0)
        || ((pkt->dst == state.settings.dmr_id) && handleOwn(ip, len, now))
        || (pkt->dst != netAir_id()) || (answers() == false)
        || (isKnown(pkt->src, now) == false))
        return;
    if ((servicesOn() == false) && (ip[IP_PACKET_PROTO] != IP_PROTO_UDP))
        return;

    switch (ip[IP_PACKET_PROTO]) {
        case IP_PROTO_TCP:
            handleTcp(ip, len, now);
            break;
        case IP_PROTO_UDP:
            handleUdp(ip, len, now);
            break;
        case IP_PROTO_ICMP:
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

    if (sent || old) {
        netServices_pause(NET_LINK_AIR, lasted);
        if (netSocket_uses(NET_LINK_AIR))
            netSocket_pause(lasted);
    }
}

/*
 * The host link by radio has its own setting, and needs the password. There
 * is one session: on USB Network it is the cable's.
 */
static void runHostlink(void)
{
    const bool wanted = (air != NULL) && servicesOn()
                     && (netbridge_active() == false)
                     && (state.settings.netServices != NET_SERVICES_OFF)
                     && (state.settings.netAirHostlink != 0)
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

    if (air->tx == TX_FREE)
        air->own = false;
    while ((air->tx == TX_FREE) && (air->rxCount > 0)) {
        handle(&air->rx[air->rxRd], now);
        pthread_mutex_lock(&mutex);
        air->rxRd = (air->rxRd + 1) % RX_PACKETS;
        air->rxCount--;
        pthread_mutex_unlock(&mutex);
    }
    if (air->tx != TX_FREE)
        return;
    if (sendOwn(now))
        return;

    struct netHostlinkPeer to = { 0 };
    size_t len = 0;
    if (netHostlink_active(true))
        len = netHostlink_output(
            now, air->out.data + IP_PACKET_HEADER + IP_PACKET_UDP_HEADER, &to);
    if (len != 0) {
        sendUdp(to.ip, to.port, NETCARD_HOSTLINK_PORT, len, now);
        return;
    }

    uint32_t dst;
    len = netServices_poll(NET_LINK_AIR, now, air->out.data + IP_PACKET_HEADER,
                           &dst);
    if (len != 0)
        sendIp(dst, IP_PROTO_TCP, len, now);
}

bool netAir_isUp(void)
{
    return (air != NULL) && answers();
}

uint8_t netAir_run(const uint32_t now)
{
    const bool wanted = isWanted();
    const uint8_t other = netbridge_active() ? NET_LINK_USB : NET_LINK_NONE;

    watch(now);
    // Its answers would be the PC's
    if (netbridge_active())
        netSocket_linkDown(NET_LINK_AIR, -ENETDOWN);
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
    return servicesOn() ? (other | NET_LINK_AIR) : other;
}

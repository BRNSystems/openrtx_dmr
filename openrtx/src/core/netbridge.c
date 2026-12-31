/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/netbridge.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "core/net_address.h"
#include "core/net_air.h"
#include "core/net_hostlink.h"
#include "core/net_services.h"
#include "core/net_socket.h"
#include "core/netcard.h"
#include "core/state.h"
#include "rtx/rtx.h"

#define TX_PACKETS 6      ///< Packets of the PC waiting for the air.
#define RX_PACKETS 2      ///< Received packets waiting for the PC.
#define QUIET_LOOKS 2     ///< Looks in a row that find a quiet channel.
#define QUIET_LOOK_MS 200 ///< Between them.
#define TX_WAIT_MS 10000  ///< A packet older than this is dropped.

/*
 * Stage of the packet at the head of the TX queue.
 */
enum txStage {
    TX_WAITING = 0, ///< For a quiet channel.
    TX_READY,       ///< For the rtx thread.
    TX_TAKEN,       ///< On air, or awaiting the answer.
    TX_DONE,        ///< txResult holds the result.
};

struct packet {
    uint32_t dst;
    uint16_t len;
    uint8_t data[NETCARD_MTU];
};

struct bridge {
    struct netcard net;  ///< USB thread only.
    long long waitSince; ///< The head came to the head.
    long long lookAt;    ///< Next look at the channel.
    struct packet tx[TX_PACKETS];
    struct packet rx[RX_PACKETS];
    uint32_t now;      ///< Tick of the last poll.
    uint8_t txRd;
    uint8_t txCount;
    uint8_t rxRd;
    uint8_t rxCount;
    uint8_t quiet; ///< Quiet looks in a row.
    uint8_t taken; ///< Packets on air together, from the head.
    enum txStage stage;
    int txResult;
};

static struct bridge *br;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * True if a packet may be sent now: the user allows it, in a mode
 * that carries IP.
 */
static bool mayTransmit(void)
{
    return (state.settings.usbNetTx != NETBRIDGE_TX_OFF)
        && rtx_carriesIp(state.channel.mode);
}

static bool channelQuiet(void)
{
    return (rtx_getRssi() < state.settings.sqlDbm)
        && (rtx_rxSquelchOpen() == false);
}

int netbridge_start(const uint32_t ownId, const uint8_t *mac)
{
    if (br != NULL)
        return -EBUSY;

    struct bridge *b = (struct bridge *)calloc(1, sizeof(struct bridge));
    if (b == NULL)
        return -ENOMEM;

    const int ret = netHostlink_start(false);
    if (ret != 0) {
        free(b);
        return ret;
    }
#ifdef CONFIG_NET_SERVICES
    netAddress_set(state.settings.netAddress, state.settings.netIp, ownId);
    netServices_readHosts();
#else
    netAddress_set(NET_ADDRESS_ID, "", ownId);
#endif
    netcard_init(&b->net, ownId, mac);

    pthread_mutex_lock(&mutex);
    br = b;
    pthread_mutex_unlock(&mutex);
    return 0;
}

void netbridge_stop(void)
{
    pthread_mutex_lock(&mutex);
    free(br);
    br = NULL;
    pthread_mutex_unlock(&mutex);
    netHostlink_stop();
    netSocket_linkDown(NET_LINK_USB, -ENETDOWN);
}

bool netbridge_active(void)
{
    return br != NULL;
}

/*
 * Queue a packet of the PC for the air, with all its fragments or not at
 * all. A full queue drops it, as a slow network does.
 */
static void queueTx(const struct netcardResult *result)
{
    size_t count = 0;
    while (netcard_fragment(result->data, result->len, count, NULL) != 0)
        count++;

    pthread_mutex_lock(&mutex);
    if ((br->txCount + count) > TX_PACKETS)
        count = 0;
    for (size_t i = 0; i < count; i++) {
        struct packet *p = &br->tx[(br->txRd + br->txCount) % TX_PACKETS];
        p->dst = result->dst;
        p->len = netcard_fragment(result->data, result->len, i, p->data);
        netAddress_toAir(p->data, p->len);
        br->txCount++;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * The services are for the PC itself only, but for the host link, which has
 * its password: a network behind the PC gets no answer. Our own connections
 * go anywhere.
 */
static size_t udpInput(const struct netcardResult *in, uint8_t *out)
{
    const struct netHostlinkPeer from = { .ip = in->srcIp,
                                          .port = in->srcPort };
    uint8_t *payload = out + NETCARD_UDP_OFFSET;
    int len;

    if (netSocket_udp(in->srcIp, in->srcPort, in->dstPort, in->data, in->len))
        return 0;
    if (!in->fromPc && (in->dstPort != NETCARD_HOSTLINK_PORT))
        return 0;

    if (in->dstPort == NETCARD_HOSTLINK_PORT)
        len = netHostlink_input(&from, in->data, in->len, br->now, payload);
    else
        len = netServices_udp(NET_LINK_USB, in->srcPort, in->dstPort,
                              in->data, in->len, payload);

    if (len < 0)
        return netcard_refuse(&br->net, in->packet, in->packetLen,
                              NETCARD_NO_PORT, out);
    if (len == 0)
        return 0;

    return netcard_udp(&br->net, out, in->srcIp, in->srcPort, in->dstPort, len);
}

size_t netbridge_fromPc(const uint8_t *frame, const size_t len, uint8_t *out)
{
    if (br == NULL)
        return 0;

    const struct netcardResult result = netcard_fromPc(&br->net, frame, len,
                                                       out);
    switch (result.action) {
        case NETCARD_REPLY:
            return result.len;

        case NETCARD_UDP:
            return udpInput(&result, out);

        case NETCARD_TCP: {
            if (netSocket_tcp(result.srcIp, result.data, result.len, br->now)
                || (result.fromPc == false))
                return 0;
            const size_t segment =
                netServices_tcp(NET_LINK_USB, result.srcIp, result.data,
                                result.len, br->now, out + NETCARD_TCP_OFFSET);
            return netcard_tcp(&br->net, out, result.srcIp, segment);
        }

        case NETCARD_SEND:
            // The radio cannot hear itself: that one is reached at the cable
            if (netAir_isSecond(result.dst))
                return netcard_refuse(&br->net, result.data, result.len,
                                      NETCARD_HOST_UNREACHABLE, out);
            if (mayTransmit() == false)
                return netcard_refuse(&br->net, result.data, result.len,
                                      NETCARD_PROHIBITED, out);
            queueTx(&result);
            return 0;

        default:
            return 0;
    }
}

/*
 * Drop the packet at the head of the TX queue.
 *
 * @return bytes of a frame that tells the PC it was not sent, or 0.
 */
static size_t endTx(const int result, uint8_t *out)
{
    struct packet *p = &br->tx[br->txRd];
    size_t len = 0;

    if (result != 0) {
        enum netcardRefusal why = NETCARD_HOST_UNREACHABLE;
        if ((result == -EPERM) || (result == -EACCES))
            why = NETCARD_PROHIBITED;
        netAddress_toCable(p->data, p->len);
        len = netcard_refuse(&br->net, p->data, p->len, why, out);
    }

    br->txRd = (br->txRd + 1) % TX_PACKETS;
    br->txCount--;
    // Those sent with it end the same way
    if (br->taken > 1) {
        br->taken--;
        return len;
    }

    br->taken = 0;
    br->stage = TX_WAITING;
    br->waitSince = 0;
    br->quiet = 0;
    return len;
}

/*
 * Keep listening whether a packet waits or not: one that comes on a channel
 * quiet for long goes at once.
 */
static void listen(const long long now)
{
    if (now < br->lookAt)
        return;

    br->lookAt = now + QUIET_LOOK_MS;
    if (channelQuiet() == false)
        br->quiet = 0;
    else if (br->quiet < QUIET_LOOKS)
        br->quiet++;
}

/*
 * Move the packet at the head of the TX queue on, under the mutex.
 */
static size_t txState(uint8_t *out, const long long now)
{
    if ((br->stage == TX_WAITING) && mayTransmit())
        listen(now);
    if (br->txCount == 0)
        return 0;
    if (br->stage == TX_DONE)
        return endTx(br->txResult, out);
    if (br->stage == TX_TAKEN)
        return 0;

    if (mayTransmit() == false)
        return endTx(-EPERM, out);

    if (br->waitSince == 0)
        br->waitSince = now;
    if ((now - br->waitSince) >= TX_WAIT_MS)
        return endTx(-ETIMEDOUT, out);

    // The last look may be old: someone could have started since
    if ((br->stage == TX_WAITING) && (br->quiet >= QUIET_LOOKS)) {
        if (channelQuiet())
            br->stage = TX_READY;
        else
            br->quiet = 0;
    }

    return 0;
}

/*
 * The host link's frame for its program.
 */
static size_t hostlinkOutput(uint8_t *out)
{
    struct netHostlinkPeer to = { 0 };
    const size_t len = netHostlink_output(br->now, out + NETCARD_UDP_OFFSET,
                                          &to);

    if (len == 0)
        return 0;
    return netcard_udp(&br->net, out, to.ip, to.port, NETCARD_HOSTLINK_PORT,
                       len);
}

static size_t tcpOutput(uint8_t *out)
{
    uint32_t dstIp = 0;
    const size_t len = netServices_poll(NET_LINK_USB, br->now,
                                        out + NETCARD_TCP_OFFSET, &dstIp);

    return netcard_tcp(&br->net, out, dstIp, len);
}

/*
 * The connection of the radio's own, through the PC.
 */
static size_t socketOutput(uint8_t *out)
{
    struct netSocketPacket packet = { 0 };
    uint8_t *segment = out + NETCARD_TCP_OFFSET;
    const size_t len = netSocket_poll(NET_LINK_USB, br->now, segment, &packet);

    if ((len == 0) || (packet.udp == false))
        return netcard_tcp(&br->net, out, packet.dst, len);

    memmove(out + NETCARD_UDP_OFFSET, segment, len);
    return netcard_udp(&br->net, out, packet.dst, packet.dstPort,
                       packet.srcPort, len);
}

size_t netbridge_poll(uint8_t *out, const long long now)
{
    size_t len = 0;

    if (br == NULL)
        return 0;

    pthread_mutex_lock(&mutex);
    br->now = (uint32_t)now;
    netcard_tick(&br->net, br->now);
    len = hostlinkOutput(out);
    while ((len == 0) && (br->rxCount > 0)) {
        const struct packet *p = &br->rx[br->rxRd];
        len = netcard_fromRadio(&br->net, p->data, p->len, out);
        br->rxRd = (br->rxRd + 1) % RX_PACKETS;
        br->rxCount--;
    }
    if (len == 0)
        len = txState(out, now);
    pthread_mutex_unlock(&mutex);

    if (len == 0)
        len = tcpOutput(out);
    if (len == 0)
        len = socketOutput(out);

    return len;
}

/*
 * A packet of the TX queue, for the rtx thread.
 *
 * @param index: its place, 0 at the head.
 */
static void fillTx(struct dmrDataPacket *pkt, const uint8_t index)
{
    const struct packet *p = &br->tx[(br->txRd + index) % TX_PACKETS];
    const bool confirmed = state.settings.usbNetTx == NETBRIDGE_TX_CONFIRMED;

    memcpy(pkt->data, p->data, p->len);
    pkt->len = p->len;
    pkt->dst = p->dst;
    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->format = confirmed ? DMR_DATA_CONFIRMED : DMR_DATA_UNCONFIRMED;
    pkt->rate = confirmed ? DMR_DATA_RATE34 : DMR_DATA_RATE12;
}

bool netbridge_takeTx(struct dmrDataPacket *pkt)
{
    bool taken = false;

    if (br == NULL)
        return false;

    pthread_mutex_lock(&mutex);
    if ((br != NULL) && (br->txCount > 0) && (br->stage == TX_READY)) {
        fillTx(pkt, 0);
        br->taken = 1;
        br->stage = TX_TAKEN;
        taken = true;
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

bool netbridge_takeNext(struct dmrDataPacket *pkt)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if ((br != NULL) && (br->stage == TX_TAKEN) && (br->txCount > 1)
        && mayTransmit()) {
        // The one before is sent: nothing to tell the PC
        br->txRd = (br->txRd + 1) % TX_PACKETS;
        br->txCount--;
        fillTx(pkt, 0);
        taken = true;
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

bool netbridge_takeMore(struct dmrDataPacket *pkt)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if ((br != NULL) && (br->stage == TX_TAKEN) && (br->txCount > br->taken)
        && mayTransmit()) {
        const struct packet *next =
            &br->tx[(br->txRd + br->taken) % TX_PACKETS];
        if (next->dst == br->tx[br->txRd].dst) {
            fillTx(pkt, br->taken);
            br->taken++;
            taken = true;
        }
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

void netbridge_keep(const size_t count)
{
    pthread_mutex_lock(&mutex);
    if ((br != NULL) && (br->stage == TX_TAKEN) && (count >= 1)
        && (count < br->taken))
        br->taken = count;
    pthread_mutex_unlock(&mutex);
}

void netbridge_txDone(const int result)
{
    pthread_mutex_lock(&mutex);
    // Not after a restart: that packet is gone
    if ((br != NULL) && (br->stage == TX_TAKEN)) {
        br->txResult = result;
        br->stage = TX_DONE;
    }
    pthread_mutex_unlock(&mutex);
}

void netbridge_rx(const struct dmrDataPacket *pkt, const uint32_t ownId)
{
    if ((br == NULL) || (pkt->sap != DMR_SAP_IP) || (pkt->len > NETCARD_MTU))
        return;
    if ((pkt->group == false) && (pkt->dst != ownId))
        return;

    pthread_mutex_lock(&mutex);
    if ((br != NULL) && (br->rxCount < RX_PACKETS)) {
        struct packet *p = &br->rx[(br->rxRd + br->rxCount) % RX_PACKETS];
        p->len = pkt->len;
        memcpy(p->data, pkt->data, pkt->len);
        br->rxCount++;
    }
    pthread_mutex_unlock(&mutex);
}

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

#include "core/hostlink.h"
#include "core/net_auth.h"
#include "core/net_services.h"
#include "core/netcard.h"
#include "core/slip.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"

#define TX_PACKETS 6      ///< Packets of the PC waiting for the air.
#define RX_PACKETS 2      ///< Received packets waiting for the PC.
#define HOSTLINK_IN 2048  ///< Host link bytes from the PC.
#define HOSTLINK_OUT 1200 ///< Longest host link frame, encoded.
#define QUIET_LOOKS 2     ///< Looks in a row that find a quiet channel.
#define QUIET_LOOK_MS 200 ///< Between them.
#define TX_WAIT_MS 10000  ///< A packet older than this is dropped.
#define WRITE_TIMEOUT_MS 500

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
    struct netAuthSession session; ///< Host link, under the mutex.
    long long waitSince; ///< The head came to the head.
    long long lookAt;    ///< Next look at the channel.
    struct packet tx[TX_PACKETS];
    struct packet rx[RX_PACKETS];
    uint32_t hostIp;   ///< PC program on the host link.
    uint32_t now;      ///< Tick of the last poll.
    uint16_t hostPort;
    uint16_t inRd;
    uint16_t inCount;
    uint16_t outLen; ///< Bytes in out, 0 when it is free.
    uint8_t txRd;
    uint8_t txCount;
    uint8_t rxRd;
    uint8_t rxCount;
    uint8_t quiet; ///< Quiet looks in a row.
    uint8_t taken; ///< Packets on air together, from the head.
    enum txStage stage;
    int txResult;
    uint8_t in[HOSTLINK_IN];
    uint8_t out[HOSTLINK_OUT];
};

static struct bridge *br;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * Whether a program is logged in to the host link, under the mutex.
 */
static bool sessionOpen(void)
{
    return netAuth_open(&br->session, state.settings.netPassword, br->now);
}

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

    netcard_init(&b->net, ownId, mac);
    netAuth_init(&b->session, netServices_random);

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
        br->txCount++;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * Queue host link bytes, under the mutex. Whole datagrams only: half a frame
 * is of no use.
 */
static void queueHostlink(const uint8_t *data, const size_t len)
{
    if ((br->inCount + len) > HOSTLINK_IN)
        return;

    for (size_t i = 0; i < len; i++)
        br->in[(br->inRd + br->inCount + i) % HOSTLINK_IN] = data[i];
    br->inCount += len;
}

/*
 * A datagram for the host link. Only those of the session get to it; a bare
 * frame, as from a program that knows of no password, is refused here.
 *
 * @return bytes of the answer.
 */
static size_t hostlinkInput(const struct netcardResult *in, uint8_t *out)
{
    const uint8_t *frames;
    size_t framesLen;

    if ((in->len > 0) && (in->data[0] == SLIP_END))
        return hostlink_refuse(in->data, in->len, out);

    pthread_mutex_lock(&mutex);
    const size_t len = netAuth_input(&br->session, state.settings.netPassword,
                                     in->data, in->len, br->now, out, &frames,
                                     &framesLen);
    if (frames != NULL) {
        br->hostIp = in->srcIp;
        br->hostPort = in->srcPort;
        queueHostlink(frames, framesLen);
    }
    pthread_mutex_unlock(&mutex);

    return len;
}

static size_t udpInput(const struct netcardResult *in, uint8_t *out)
{
    uint8_t *payload = out + NETCARD_UDP_OFFSET;
    int len;

    if (in->dstPort == NETCARD_HOSTLINK_PORT)
        len = hostlinkInput(in, payload);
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
            const size_t segment =
                netServices_tcp(result.srcIp, result.data, result.len, br->now,
                                out + NETCARD_TCP_OFFSET);
            return netcard_tcp(&br->net, out, result.srcIp, segment);
        }

        case NETCARD_SEND:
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
    const struct packet *p = &br->tx[br->txRd];
    size_t len = 0;

    if (result != 0) {
        enum netcardRefusal why = NETCARD_HOST_UNREACHABLE;
        if ((result == -EPERM) || (result == -EACCES))
            why = NETCARD_PROHIBITED;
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
 * The host link's frame for its program, under the mutex.
 */
static size_t hostlinkOutput(uint8_t *out)
{
    uint8_t *payload = out + NETCARD_UDP_OFFSET;
    size_t len = br->outLen;

    br->outLen = 0;
    if ((len == 0) || (sessionOpen() == false))
        return 0;

    memcpy(payload + NET_AUTH_DATA_OFFSET, br->out, len);
    len = netAuth_seal(&br->session, payload, len);
    return netcard_udp(&br->net, out, br->hostIp, br->hostPort,
                       NETCARD_HOSTLINK_PORT, len);
}

static size_t tcpOutput(uint8_t *out)
{
    uint32_t dstIp = 0;
    const size_t len = netServices_poll(br->now, out + NETCARD_TCP_OFFSET,
                                        &dstIp);

    return netcard_tcp(&br->net, out, dstIp, len);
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

ssize_t netbridge_read(void *buf, const size_t len)
{
    uint8_t *dst = (uint8_t *)buf;
    size_t n = 0;

    pthread_mutex_lock(&mutex);
    if (br != NULL) {
        n = (br->inCount < len) ? br->inCount : len;
        for (size_t i = 0; i < n; i++)
            dst[i] = br->in[(br->inRd + i) % HOSTLINK_IN];
        br->inRd = (br->inRd + n) % HOSTLINK_IN;
        br->inCount -= n;
    }
    pthread_mutex_unlock(&mutex);

    return n;
}

ssize_t netbridge_write(const void *buf, const size_t len)
{
    if (len > HOSTLINK_OUT)
        return -1;

    for (int waited = 0; waited < WRITE_TIMEOUT_MS; waited++) {
        bool done = false;

        pthread_mutex_lock(&mutex);
        if ((br == NULL) || (sessionOpen() == false)) {
            pthread_mutex_unlock(&mutex);
            return -1;
        }
        if (br->outLen == 0) {
            memcpy(br->out, buf, len);
            br->outLen = len;
            done = true;
        }
        pthread_mutex_unlock(&mutex);

        if (done)
            return len;
        sleepFor(0, 1);
    }

    return -1;
}

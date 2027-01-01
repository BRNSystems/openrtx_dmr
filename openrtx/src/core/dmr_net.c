/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/auto_tx.h"
#include "core/dmr_net.h"
#include "core/converter.h"
#include "core/net_air.h"
#include "core/netbridge.h"
#include "core/remote_status.h"
#include "core/state.h"
#include "protocols/data/dmr_icmp.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define STATION_MAX 0xFFFFFF
#define RADIO_NET 12          ///< Radio N has the address 12.N.
#define ADDRESS_PARTS 4
#define QUIET_LOOKS 2         ///< Looks in a row that find a quiet channel.
#define QUIET_LOOK_MS 100
#define REPLY_MAX_AGE_MS 5000 ///< An answer later than this is of no use.
#define IP_HEADER 20
#define PROTO_ICMP 1
#define PROTO_TCP 6
#define PROTO_UDP 17

/**
 * The tools, on the heap while they are open.
 */
struct dmrNet {
    struct dmrPingStatus ping;
    struct dmrHeard heard[DMR_NET_HEARD]; ///< Ring.
    uint32_t at; ///< Time of the last step of the ping.
    uint16_t id; ///< Of the series, in the packets.
    uint16_t size;
    uint8_t heardCount;
    uint8_t heardNext; ///< Place of the next one in the ring.
    bool changed;      ///< Something new to show.
};

/**
 * An answer waiting for a quiet channel, on the heap.
 */
struct reply {
    uint32_t since;
    struct dmrDataPacket pkt;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct dmrNet *net;  ///< Under the mutex.
static struct reply *reply; ///< Under the mutex.
static uint32_t lookedAt;   ///< Last look at the channel.
static uint8_t quiet;       ///< Quiet looks in a row, under the mutex.

/*
 * The services of the radio, core/net_air.h, send through here too.
 */
#ifdef CONFIG_NET_SERVICES
#define SERVICES_WAIT() netAir_waiting()
#define SERVICES_TAKE(pkt, now) netAir_takeTx(pkt, now)
#define REPLY_ALLOWED(now) netAir_claim(now)
#define REMOTE_TAKE(pkt, id, now) remoteStatus_takeTx(pkt, id, now)
#define REMOTE_RX(pkt, id) remoteStatus_rx(pkt, id)
#define IS_SECOND(id) netAir_isSecond(id)
#else
#define SERVICES_WAIT() false
#define SERVICES_TAKE(pkt, now) false
#define REPLY_ALLOWED(now) true
#define REMOTE_TAKE(pkt, id, now) false
#define IS_SECOND(id) false
#define REMOTE_RX(pkt, id) \
    do {                   \
    } while (0)
#endif

uint32_t dmrNet_station(const char *text)
{
    uint32_t parts[ADDRESS_PARTS] = { 0 };
    size_t part = 0;
    bool digit = false;

    for (; *text != '\0'; text++) {
        if (*text == '.') {
            if (!digit || (++part >= ADDRESS_PARTS))
                return 0;
            digit = false;
            continue;
        }
        if ((*text < '0') || (*text > '9') || (parts[part] > STATION_MAX))
            return 0;
        parts[part] = (parts[part] * 10) + (*text - '0');
        digit = true;
    }

    if (!digit)
        return 0;
    if (part == 0)
        return (parts[0] <= STATION_MAX) ? parts[0] : 0;
    if ((part != (ADDRESS_PARTS - 1)) || (parts[0] != RADIO_NET)
        || (parts[1] > UINT8_MAX) || (parts[2] > UINT8_MAX)
        || (parts[3] > UINT8_MAX))
        return 0;

    return (parts[1] << 16) | (parts[2] << 8) | parts[3];
}

int dmrNet_open(void)
{
    struct dmrNet *n = calloc(1, sizeof(*n));

    if (n == NULL)
        return -ENOMEM;

    pthread_mutex_lock(&mutex);
    free(net);
    net = n;
    pthread_mutex_unlock(&mutex);
    return 0;
}

void dmrNet_close(void)
{
    pthread_mutex_lock(&mutex);
    free(net);
    net = NULL;
    pthread_mutex_unlock(&mutex);
}

int dmrNet_check(void)
{
    if (!rtx_carriesIp(state.channel.mode))
        return -ENOTSUP;
    if ((state.settings.dmr_id == 0) || (state.settings.dmr_id > STATION_MAX))
        return -EADDRNOTAVAIL;

    return (state_rxOnly() || state.txDisable
            || converter_txBlocked(&state.settings)) ?
               -EPERM :
               0;
}

static bool running(const struct dmrPingStatus *ping)
{
    return (ping->state == DMR_PING_WAITING) || (ping->state == DMR_PING_SENT)
        || (ping->state == DMR_PING_PAUSE);
}

int dmrNet_ping(const uint32_t station, const uint16_t count, const size_t size,
                const uint32_t now)
{
    const int ret = dmrNet_check();

    if (ret != 0)
        return ret;
    if ((station == 0) || (station > STATION_MAX) || (count == 0)
        || (station == state.settings.dmr_id) || IS_SECOND(station)
        || (size > DMR_ICMP_DATA_MAX))
        return -EINVAL;

    pthread_mutex_lock(&mutex);
    if (net != NULL) {
        memset(&net->ping, 0, sizeof(net->ping));
        net->ping.station = station;
        net->ping.count = count;
        net->ping.state = DMR_PING_WAITING;
        net->size = size;
        net->id = now & UINT16_MAX;
        net->at = now;
    }
    pthread_mutex_unlock(&mutex);

    return 0;
}

static void end(const int error)
{
    net->ping.state = DMR_PING_DONE;
    net->ping.error = error;
    net->changed = true;
}

void dmrNet_stop(void)
{
    pthread_mutex_lock(&mutex);
    if ((net != NULL) && running(&net->ping))
        end(-ECANCELED);
    pthread_mutex_unlock(&mutex);
}

void dmrNet_status(struct dmrPingStatus *status)
{
    memset(status, 0, sizeof(*status));
    pthread_mutex_lock(&mutex);
    if (net != NULL)
        *status = net->ping;
    pthread_mutex_unlock(&mutex);
}

size_t dmrNet_heard(struct dmrHeard *heard)
{
    size_t count = 0;

    pthread_mutex_lock(&mutex);
    if (net != NULL) {
        for (; count < net->heardCount; count++)
            heard[count] =
                net->heard[(net->heardNext + DMR_NET_HEARD - 1 - count)
                           % DMR_NET_HEARD];
    }
    pthread_mutex_unlock(&mutex);

    return count;
}

/*
 * The result of a ping is there.
 */
static void result(const uint32_t now)
{
    net->at = now;
    net->ping.state = DMR_PING_PAUSE;
    if (net->ping.sent >= net->ping.count)
        end(0);
    net->changed = true;
}

static void lost(const uint8_t why, const uint32_t now)
{
    net->ping.lost++;
    net->ping.lastMs = 0;
    net->ping.loss = why;
    result(now);
}

static void pollPing(const uint32_t now)
{
    struct dmrPingStatus *ping = &net->ping;

    if ((ping->state == DMR_PING_SENT)
        && ((now - net->at) >= DMR_NET_TIMEOUT_MS)) {
        lost(DMR_PING_SILENCE, now);
    } else if ((ping->state == DMR_PING_PAUSE)
               && ((now - net->at) >= DMR_NET_INTERVAL_MS)) {
        ping->state = DMR_PING_WAITING;
        net->changed = true;
    }
}

bool dmrNet_poll(const uint32_t now)
{
    if ((net == NULL) && (reply == NULL) && !SERVICES_WAIT())
        return false;

    const bool look = (now - lookedAt) >= QUIET_LOOK_MS;
    const bool isQuiet = look && rtx_channelQuiet();
    const int check = dmrNet_check();
    bool changed = false;

    pthread_mutex_lock(&mutex);
    if (look) {
        lookedAt = now;
        quiet = isQuiet ? (quiet + 1) : 0;
        if (quiet > QUIET_LOOKS)
            quiet = QUIET_LOOKS;
    }

    if ((reply != NULL)
        && ((check != 0) || ((now - reply->since) >= REPLY_MAX_AGE_MS))) {
        free(reply);
        reply = NULL;
    }

    if (net != NULL) {
        if (running(&net->ping) && (check != 0))
            end(check);
        pollPing(now);
        changed = net->changed;
        net->changed = false;
    }
    pthread_mutex_unlock(&mutex);

    return changed;
}

bool dmrNet_takeTx(struct dmrDataPacket *pkt, const uint32_t ownId,
                   const uint32_t now)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if (quiet < QUIET_LOOKS) {
        taken = false;
    } else if (reply != NULL) {
        // The time on the air is limited: then there is no answer
        taken = autoTx_left(now) && REPLY_ALLOWED(now);
        if (taken)
            autoTx_count(now);
        *pkt = reply->pkt;
        pkt->reply = true;
        free(reply);
        reply = NULL;
    } else if ((net != NULL) && (net->ping.state == DMR_PING_WAITING)) {
        const struct dmrEcho echo = { DMR_ICMP_ECHO, net->id,
                                      ++net->ping.sent };
        dmrIcmp_request(pkt, ownId, net->ping.station, &echo, net->size);
        net->ping.state = DMR_PING_SENT;
        net->at = now;
        net->changed = true;
        taken = true;
    } else {
        taken = REMOTE_TAKE(pkt, ownId, now) || SERVICES_TAKE(pkt, now);
    }
    if (taken)
        quiet = 0;
    pthread_mutex_unlock(&mutex);

    return taken;
}

static void remember(const struct dmrDataPacket *pkt)
{
    struct dmrHeard *heard = &net->heard[net->heardNext];
    const uint8_t *ip = pkt->data;

    memset(heard, 0, sizeof(*heard));
    heard->src = pkt->src;
    heard->dst = pkt->dst;
    heard->group = pkt->group;
    heard->len = pkt->len;
    heard->sap = pkt->sap;
    if ((pkt->sap == DMR_SAP_IP) && (pkt->len >= (IP_HEADER + 4))
        && ((ip[0] >> 4) == 4)) {
        const uint8_t *payload = ip + ((ip[0] & 0x0F) * 4);
        heard->protocol = ip[9];
        if ((payload + 4) > (ip + pkt->len))
            heard->protocol = 0;
        else if (heard->protocol == PROTO_ICMP)
            heard->type = payload[0];
        else if ((heard->protocol == PROTO_UDP)
                 || (heard->protocol == PROTO_TCP))
            heard->port = (payload[2] << 8) | payload[3];
    }

    net->heardNext = (net->heardNext + 1) % DMR_NET_HEARD;
    if (net->heardCount < DMR_NET_HEARD)
        net->heardCount++;
    net->changed = true;
}

static void answered(const struct dmrDataPacket *pkt,
                     const struct dmrEcho *echo, const uint32_t now)
{
    struct dmrPingStatus *ping = &net->ping;

    if ((ping->state != DMR_PING_SENT) || (pkt->src != ping->station)
        || (echo->id != net->id) || (echo->seq != ping->sent))
        return;

    ping->lastMs = now - net->at;
    ping->sumMs += ping->lastMs;
    if ((ping->answers == 0) || (ping->lastMs < ping->minMs))
        ping->minMs = ping->lastMs;
    if (ping->lastMs > ping->maxMs)
        ping->maxMs = ping->lastMs;
    ping->answers++;
    result(now);
}

/*
 * An error about a packet of ours. Only one about the ping that waits has an
 * effect, as anyone can send them (RFC 5927).
 */
static void refused(const struct dmrDataPacket *pkt, const uint32_t now)
{
    const struct dmrPingStatus *ping = &net->ping;
    struct dmrEcho echo;
    uint32_t station;

    if ((dmrIcmp_parseError(pkt, &station, &echo) == false)
        || (ping->state != DMR_PING_SENT) || (station != ping->station)
        || (echo.id != net->id) || (echo.seq != ping->sent))
        return;

    lost((echo.type == DMR_ICMP_UNREACHABLE) ? DMR_PING_UNREACHABLE :
                                               DMR_PING_TIME_EXCEEDED,
         now);
}

/*
 * Another radio pings this one. With USB Network on, the PC answers for the
 * own ID.
 */
static void asked(const struct dmrDataPacket *pkt, const uint32_t now)
{
    if ((state.settings.dmrPingReply == 0) || (reply != NULL)
        || (netbridge_active() && !IS_SECOND(pkt->dst)))
        return;

    reply = malloc(sizeof(*reply));
    if (reply == NULL)
        return;
    reply->since = now;
    reply->pkt = *pkt;
    dmrIcmp_reply(&reply->pkt);
}

void dmrNet_rx(const struct dmrDataPacket *pkt, const uint32_t ownId,
               const uint32_t now)
{
    struct dmrEcho echo;
    const bool toSecond = IS_SECOND(pkt->dst) && !pkt->group;
    const bool toUs = (pkt->dst == ownId) && (pkt->src != ownId);
    const bool isEcho = (toUs || toSecond) && dmrIcmp_parse(pkt, &echo);

    pthread_mutex_lock(&mutex);
    if (net != NULL)
        remember(pkt);
    if (isEcho && (echo.type == DMR_ICMP_ECHO))
        asked(pkt, now);
    else if (isEcho && toUs && (net != NULL))
        answered(pkt, &echo, now);
    else if (toUs && (net != NULL))
        refused(pkt, now);
    pthread_mutex_unlock(&mutex);
    REMOTE_RX(pkt, ownId);
}

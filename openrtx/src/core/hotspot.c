/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_HOTSPOT

#include "core/hotspot.h"
#include "core/relay_tx.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define TX_BYTES 760U     ///< 0.6 s of System Fusion, 1.1 s of D-STAR.
#define RX_BYTES 370U     ///< Three frames of System Fusion.
#define START_BUFFER_MS 200
#define START_IDLE_MS 200 ///< Nothing more came: it was a short one.
#define START_WAIT_MS 2000
#define CLAIM_MS 1000     ///< Airtime that has to be left.
#define POLL_MS 5

/**
 * Frames in a row, each its type and its data.
 */
struct ring {
    uint8_t *bytes;
    uint16_t size;
    uint16_t read;  ///< Oldest byte.
    uint16_t count; ///< Bytes used.
};

/**
 * Allocated by START, the bytes of both rings behind it.
 */
struct hotspot {
    struct ring rx;      ///< For the PC.
    struct ring tx;      ///< From the PC.
    uint32_t received;   ///< Frames queued for the PC.
    uint32_t dropped;    ///< Frames lost, either way.
    uint32_t sent;       ///< Frames handed to the rtx thread.
    uint32_t now;        ///< Tick of the last hotspot_run().
    uint32_t firstAt;    ///< Tick of the oldest frame of tx, while it waits.
    uint32_t lastAt;     ///< Tick of the newest one.
    uint16_t bufferedMs; ///< Air time of tx.
    uint8_t ends;        ///< Ends in tx.
    bool inCall;         ///< The PC has sent a header, and no end yet.
    bool isGranted;      ///< It may be transmitted now.
    bool isSending;      ///< The rtx thread transmits it.
    uint8_t storage[RX_BYTES + TX_BYTES];
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct hotspot *hotspot; ///< NULL while stopped, under the mutex.

/*
 * Data bytes of a frame, negative for an unknown type.
 */
static int dataBytes(const uint8_t type)
{
    switch (type) {
        case HOTSPOT_DSTAR_HEADER:
            return 41;
        case HOTSPOT_DSTAR_DATA:
            return 12;
        case HOTSPOT_YSF_DATA:
            return HOTSPOT_DATA_MAX;
        case HOTSPOT_DSTAR_LOST:
        case HOTSPOT_DSTAR_END:
        case HOTSPOT_YSF_LOST:
            return 0;
        default:
            return -EINVAL;
    }
}

static uint16_t airMs(const uint8_t type)
{
    if (type == HOTSPOT_YSF_DATA)
        return 100;

    return (type == HOTSPOT_DSTAR_DATA) ? 20 : 0;
}

static uint8_t modeOf(const uint8_t type)
{
    return (type < HOTSPOT_YSF_DATA) ? OPMODE_DSTAR : OPMODE_YSF;
}

static void copyIn(struct ring *ring, const uint8_t *bytes, const size_t n)
{
    for (size_t i = 0; i < n; i++) {
        ring->bytes[(ring->read + ring->count) % ring->size] = bytes[i];
        ring->count++;
    }
}

static void copyOut(struct ring *ring, uint8_t *bytes, const size_t n)
{
    for (size_t i = 0; i < n; i++) {
        bytes[i] = ring->bytes[ring->read];
        ring->read = (ring->read + 1) % ring->size;
        ring->count--;
    }
}

static bool put(struct ring *ring, const uint8_t type, const uint8_t *data)
{
    const size_t length = dataBytes(type);

    if ((ring->count + 1 + length) > ring->size)
        return false;

    copyIn(ring, &type, 1);
    copyIn(ring, data, length);
    return true;
}

static uint8_t get(struct ring *ring, uint8_t *data)
{
    uint8_t type;

    if (ring->count == 0)
        return HOTSPOT_NONE;

    copyOut(ring, &type, 1);
    copyOut(ring, data, dataBytes(type));
    return type;
}

static void dropTx(void)
{
    uint8_t data[HOTSPOT_DATA_MAX];

    while (get(&hotspot->tx, data) != HOTSPOT_NONE)
        hotspot->dropped++;
    hotspot->bufferedMs = 0;
    hotspot->ends = 0;
    hotspot->inCall = false;
}

static int start(void)
{
    struct hotspot *const fresh = calloc(1, sizeof(struct hotspot));

    if (fresh == NULL)
        return -ENOMEM;
    fresh->rx.bytes = fresh->storage;
    fresh->rx.size = RX_BYTES;
    fresh->tx.bytes = fresh->storage + RX_BYTES;
    fresh->tx.size = TX_BYTES;

    hotspot_stop();
    pthread_mutex_lock(&mutex);
    hotspot = fresh;
    pthread_mutex_unlock(&mutex);

    return 0;
}

static bool mayQueue(void)
{
    const uint8_t mode = state.channel.mode;

    // Its own transmission makes the relay busy, which is no reason here
    return (state.settings.hotspotTx != 0)
        && ((mode == OPMODE_YSF) || (mode == OPMODE_DSTAR))
        && (relayTx_allowed() != -EPERM);
}

/*
 * Under the mutex.
 */
static int queueTx(const uint8_t type, const uint8_t *data)
{
    if (hotspot == NULL)
        return -EPERM;
    if (((type == HOTSPOT_DSTAR_DATA) || (type == HOTSPOT_DSTAR_END))
        && !hotspot->inCall)
        return -EINVAL;

    const bool wasEmpty = (hotspot->tx.count == 0);
    if (put(&hotspot->tx, type, data) == false)
        return -EBUSY;

    if (wasEmpty)
        hotspot->firstAt = hotspot->now;
    hotspot->lastAt = hotspot->now;
    hotspot->bufferedMs += airMs(type);
    if (type == HOTSPOT_DSTAR_HEADER)
        hotspot->inCall = true;
    if (type == HOTSPOT_DSTAR_END) {
        hotspot->inCall = false;
        hotspot->ends++;
    }

    return 0;
}

static int sendFrame(const uint8_t *frame, const size_t len)
{
    if ((len < 1) || (dataBytes(frame[0]) != (int)(len - 1))
        || (frame[0] == HOTSPOT_DSTAR_LOST) || (frame[0] == HOTSPOT_YSF_LOST))
        return -EINVAL;
    if (!mayQueue() || (modeOf(frame[0]) != state.channel.mode))
        return -EPERM;

    pthread_mutex_lock(&mutex);
    const int ret = queueTx(frame[0], frame + 1);
    pthread_mutex_unlock(&mutex);

    return ret;
}

static void putLe32(uint8_t *p, const uint32_t value)
{
    for (size_t i = 0; i < sizeof(value); i++)
        p[i] = (value >> (8 * i)) & 0xFF;
}

static void getStatus(uint8_t *resp)
{
    memset(resp, 0, HOTSPOT_STATUS_BYTES);
    const bool allowed = mayQueue();

    pthread_mutex_lock(&mutex);
    if (hotspot != NULL) {
        const uint16_t room = hotspot->tx.size - hotspot->tx.count;
        resp[0] = HOSTLINK_HOTSPOT_STARTED
                | (allowed ? HOSTLINK_HOTSPOT_TX_ALLOWED : 0)
                | (hotspot->isSending ? HOSTLINK_HOTSPOT_SENDING : 0);
        resp[2] = room & 0xFF;
        resp[3] = room >> 8;
        putLe32(resp + 4, hotspot->received);
        putLe32(resp + 8, hotspot->dropped);
        putLe32(resp + 12, hotspot->sent);
    }
    pthread_mutex_unlock(&mutex);

    resp[1] = state.channel.mode;
}

int hotspot_command(const uint8_t *arg, const size_t len, uint8_t *resp,
                    size_t *respLen)
{
    if (len < 1)
        return -EINVAL;
    if (arg[0] == HOSTLINK_HOTSPOT_SEND)
        return sendFrame(arg + 1, len - 1);
    if (len != 1)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_HOTSPOT_START:
            return start();
        case HOSTLINK_HOTSPOT_STOP:
            hotspot_stop();
            return 0;
        case HOSTLINK_HOTSPOT_STATUS:
            getStatus(resp);
            *respLen = HOTSPOT_STATUS_BYTES;
            return 0;
        default:
            return -ENOTSUP;
    }
}

size_t hotspot_event(uint8_t *payload)
{
    uint8_t type = HOTSPOT_NONE;

    pthread_mutex_lock(&mutex);
    if (hotspot != NULL)
        type = get(&hotspot->rx, payload + 1);
    pthread_mutex_unlock(&mutex);

    if (type == HOTSPOT_NONE)
        return 0;
    payload[0] = type;
    return 1 + (size_t)dataBytes(type);
}

void hotspot_stop(void)
{
    pthread_mutex_lock(&mutex);
    free(hotspot);
    hotspot = NULL;
    pthread_mutex_unlock(&mutex);
}

/*
 * Whether enough waits for a transmission, or all of a short one.
 */
static bool isComplete(const uint32_t now)
{
    return (hotspot->bufferedMs >= START_BUFFER_MS) || (hotspot->ends > 0)
        || ((now - hotspot->lastAt) >= START_IDLE_MS);
}

/*
 * Ask for the transmission of what waits. Without the mutex around the relay,
 * which asks the rtx thread's side. Only this thread grants.
 */
static void askRelay(const uint32_t now)
{
    const int ret = relayTx_claim(CLAIM_MS, now);

    pthread_mutex_lock(&mutex);
    if (ret == 0)
        hotspot->isGranted = true;
    else if (ret != -EBUSY)
        dropTx();
    pthread_mutex_unlock(&mutex);
}

void hotspot_run(const uint32_t now)
{
    // Only this thread starts and stops
    if (hotspot == NULL)
        return;

    // Looked at all the time, so that a transmission need not wait for it
    const bool quiet = relayTx_quiet(now);
    const bool active = relayTx_active();
    bool wanted = false;

    pthread_mutex_lock(&mutex);
    hotspot->now = now;
    if (hotspot->isGranted && !active) {
        // Over its time, or the transmission never began
        hotspot->isGranted = false;
        dropTx();
    }
    if (!hotspot->isGranted && (hotspot->tx.count > 0)) {
        if ((now - hotspot->firstAt) >= START_WAIT_MS)
            dropTx();
        else
            wanted = isComplete(now);
    }
    pthread_mutex_unlock(&mutex);

    if (wanted && quiet && !active)
        askRelay(now);
}

bool hotspot_isStarted(void)
{
    return hotspot != NULL;
}

void hotspot_receive(const uint8_t type, const uint8_t *data)
{
    pthread_mutex_lock(&mutex);
    if (hotspot != NULL) {
        if (put(&hotspot->rx, type, data))
            hotspot->received++;
        else
            hotspot->dropped++;
    }
    pthread_mutex_unlock(&mutex);
}

bool hotspot_maySend(const rtxStatus_t *status)
{
    if ((hotspot == NULL) || rtx_ownTxDisabled(status, false))
        return false;

    bool ready = false;
    pthread_mutex_lock(&mutex);
    if ((hotspot != NULL) && hotspot->isGranted && (hotspot->tx.count > 0)) {
        const uint8_t type = hotspot->tx.bytes[hotspot->tx.read];
        ready = (modeOf(type) == status->opMode);
        hotspot->isSending = ready;
    }
    pthread_mutex_unlock(&mutex);

    return ready;
}

/*
 * Take a frame, or HOTSPOT_NONE if none waits. False if none may come.
 */
static bool tryTake(uint8_t *type, uint8_t *data)
{
    bool may = false;

    pthread_mutex_lock(&mutex);
    if ((hotspot != NULL) && hotspot->isGranted && hotspot->isSending) {
        may = true;
        *type = get(&hotspot->tx, data);
        if (*type != HOTSPOT_NONE) {
            hotspot->sent++;
            hotspot->bufferedMs -= airMs(*type);
            hotspot->ends -= (*type == HOTSPOT_DSTAR_END) ? 1 : 0;
        }
    }
    pthread_mutex_unlock(&mutex);

    return may;
}

uint8_t hotspot_take(uint8_t *data, const uint32_t waitMs)
{
    uint8_t type = HOTSPOT_NONE;

    for (uint32_t waited = 0; tryTake(&type, data); waited += POLL_MS) {
        if ((type != HOTSPOT_NONE) || (waited >= waitMs))
            break;
        sleepFor(0, POLL_MS);
    }

    return type;
}

void hotspot_sent(const bool ended)
{
    pthread_mutex_lock(&mutex);
    if ((hotspot != NULL) && hotspot->isSending) {
        hotspot->isSending = false;
        hotspot->isGranted = false;
        if (ended == false)
            dropTx();
        hotspot->firstAt = hotspot->now;
    }
    pthread_mutex_unlock(&mutex);
}

#endif // CONFIG_HOTSPOT

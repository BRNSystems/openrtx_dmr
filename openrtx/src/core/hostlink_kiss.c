/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_kiss.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define AX25_CONTROL_UI 0x03U    ///< Unnumbered information.
#define AX25_PID_NO_LAYER3 0xF0U ///< No layer 3 protocol.
#define AX25_SSID_REPEATED 0x80U ///< H bit of a digipeater address.
#define AX25_SSID_RESERVED 0x60U ///< Reserved bits, set on the air.
#define AX25_END_OF_ADDRESSES 1U ///< Bit 0 of the last address.
#define AX25_SSID_SHIFT 1U
#define AX25_HEADER_BYTES 2U     ///< Control and PID.
#define AX25_MIN_BYTES (2U * HOSTLINK_KISS_ADDRESS_BYTES + AX25_HEADER_BYTES)

/** One AX.25 frame waiting. */
struct kissFrame {
    uint16_t length;                       ///< Bytes in data.
    uint8_t data[HOSTLINK_KISS_FRAME_MAX]; ///< The frame.
};

/** Queues and counters, allocated by START or for the setting. */
struct kissState {
    struct kissFrame rx[HOSTLINK_KISS_QUEUE_FRAMES]; ///< For the PC.
    struct kissFrame tx[HOSTLINK_KISS_QUEUE_FRAMES]; ///< From the PC.
    uint32_t received; ///< Frames queued for the PC.
    uint32_t dropped;  ///< Received frames lost to a full queue.
    uint32_t sent;     ///< Frames handed to the rtx thread.
    uint8_t rxRead;    ///< Oldest frame of rx.
    uint8_t rxCount;   ///< Frames in rx.
    uint8_t txRead;    ///< Oldest frame of tx.
    uint8_t txCount;   ///< Frames in tx, waiting for the rtx thread.
    bool started;      ///< START was given: frames go as events.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct kissState *kiss; ///< NULL while stopped, under the mutex.

static bool validCallsignChar(const char c)
{
    return ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9'));
}

static bool validAddress(const struct ax25_address *address)
{
    if (address->ssid > AX25_SSID_MASK)
        return false;

    size_t length = 0;
    while ((length < AX25_CALLSIGN_LENGTH)
           && (address->callsign[length] != 0)) {
        if (!validCallsignChar(address->callsign[length]))
            return false;
        length++;
    }

    return length > 0;
}

static void packAddress(uint8_t *out, const struct ax25_address *address,
                        const bool last)
{
    bool end = false;
    for (size_t i = 0; i < AX25_CALLSIGN_LENGTH; i++) {
        end = end || (address->callsign[i] == 0);
        out[i] = (uint8_t)((end ? ' ' : address->callsign[i]) << 1);
    }

    out[AX25_CALLSIGN_LENGTH] =
        (uint8_t)(AX25_SSID_RESERVED | (address->ssid << AX25_SSID_SHIFT)
                  | (address->repeated ? AX25_SSID_REPEATED : 0U)
                  | (last ? AX25_END_OF_ADDRESSES : 0U));
}

/**
 * @return true when the address was read and its end marker is set.
 */
static bool unpackAddress(const uint8_t *in, struct ax25_address *address,
                          bool *last)
{
    size_t length = 0;
    bool spaces = false;
    memset(address, 0, sizeof(*address));

    for (size_t i = 0; i < AX25_CALLSIGN_LENGTH; i++) {
        if ((in[i] & 1U) != 0)
            return false;

        const char c = (char)(in[i] >> 1);
        if (c == ' ') {
            spaces = true;
        } else if (spaces || !validCallsignChar(c)) {
            return false;
        } else {
            address->callsign[length++] = c;
        }
    }

    const uint8_t ssid = in[AX25_CALLSIGN_LENGTH];
    address->ssid = (ssid >> AX25_SSID_SHIFT) & AX25_SSID_MASK;
    address->repeated = (ssid & AX25_SSID_REPEATED) != 0;
    *last = (ssid & AX25_END_OF_ADDRESSES) != 0;
    return length > 0;
}

size_t hostlink_kissPack(const struct ax25_address *destination,
                         const struct ax25_address *source,
                         const struct ax25_path *path,
                         const uint8_t *information, const size_t length,
                         uint8_t *out, const size_t capacity)
{
    const size_t hops = (path != NULL) ? path->length : 0;
    const size_t total = (2U + hops) * HOSTLINK_KISS_ADDRESS_BYTES
                       + AX25_HEADER_BYTES + length;

    if ((hops > AX25_MAX_PATH) || (length > HOSTLINK_KISS_INFO_MAX)
        || (total > capacity) || !validAddress(destination)
        || !validAddress(source))
        return 0;

    for (size_t i = 0; i < hops; i++) {
        if (!validAddress(&path->address[i]))
            return 0;
    }

    size_t n = 0;
    packAddress(out + n, destination, false);
    n += HOSTLINK_KISS_ADDRESS_BYTES;
    packAddress(out + n, source, hops == 0);
    n += HOSTLINK_KISS_ADDRESS_BYTES;
    for (size_t i = 0; i < hops; i++) {
        packAddress(out + n, &path->address[i], i == (hops - 1));
        n += HOSTLINK_KISS_ADDRESS_BYTES;
    }

    out[n++] = AX25_CONTROL_UI;
    out[n++] = AX25_PID_NO_LAYER3;
    memcpy(out + n, information, length);
    return n + length;
}

bool hostlink_kissUnpack(const uint8_t *frame, const size_t length,
                         struct ax25_address *destination,
                         struct ax25_address *source, struct ax25_path *path,
                         uint8_t *information, const size_t capacity,
                         size_t *informationLength)
{
    bool last;
    size_t n = 0;

    if (length < AX25_MIN_BYTES)
        return false;

    // The destination is never the last address
    if (!unpackAddress(frame, destination, &last) || last)
        return false;
    n += HOSTLINK_KISS_ADDRESS_BYTES;

    if (!unpackAddress(frame + n, source, &last))
        return false;
    n += HOSTLINK_KISS_ADDRESS_BYTES;

    path->length = 0;
    while (!last) {
        if ((path->length >= AX25_MAX_PATH)
            || ((n + HOSTLINK_KISS_ADDRESS_BYTES + AX25_HEADER_BYTES) > length)
            || !unpackAddress(frame + n, &path->address[path->length], &last))
            return false;

        path->length++;
        n += HOSTLINK_KISS_ADDRESS_BYTES;
    }

    if (((n + AX25_HEADER_BYTES) > length) || (frame[n] != AX25_CONTROL_UI)
        || (frame[n + 1] != AX25_PID_NO_LAYER3))
        return false;
    n += AX25_HEADER_BYTES;

    *informationLength = length - n;
    if ((*informationLength > HOSTLINK_KISS_INFO_MAX)
        || (*informationLength > capacity))
        return false;

    memcpy(information, frame + n, *informationLength);
    return true;
}

bool hostlink_kissTxAllowed(const bool setting, const bool aprsMode,
                            const bool txDisabled)
{
    return setting && aprsMode && !txDisabled;
}

/*
 * The same decision, from the radio's state.
 */
static bool txAllowedNow(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();
    return hostlink_kissTxAllowed(state.settings.kissTx != 0,
                                  status.opMode == OPMODE_APRS,
                                  rtx_ownTxDisabled(&status, false));
}

static int startBridge(void)
{
    pthread_mutex_lock(&mutex);
    if (kiss == NULL)
        kiss = malloc(sizeof(*kiss));

    const int ret = (kiss != NULL) ? 0 : -ENOMEM;
    if (kiss != NULL) {
        memset(kiss, 0, sizeof(*kiss));
        kiss->started = true;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

void hostlink_kissPoll(const bool serial)
{
    pthread_mutex_lock(&mutex);
    if (serial && (kiss == NULL)) {
        kiss = calloc(1, sizeof(*kiss));
    } else if (!serial && (kiss != NULL) && !kiss->started) {
        free(kiss);
        kiss = NULL;
    }

    if ((kiss != NULL) && (kiss->txCount > 0) && !txAllowedNow())
        kiss->txCount = 0;
    pthread_mutex_unlock(&mutex);
}

bool hostlink_kissRaw(void)
{
    pthread_mutex_lock(&mutex);
    const bool raw = (kiss != NULL) && !kiss->started;
    pthread_mutex_unlock(&mutex);

    return raw;
}

void hostlink_kissEventsOff(void)
{
    pthread_mutex_lock(&mutex);
    free(kiss);
    kiss = NULL;
    pthread_mutex_unlock(&mutex);
}

static int sendFrame(const uint8_t *frame, const size_t length)
{
    struct ax25_address destination;
    struct ax25_address source;
    struct ax25_path path;
    uint8_t information[HOSTLINK_KISS_INFO_MAX];
    size_t informationLength;

    if (!hostlink_kissUnpack(frame, length, &destination, &source, &path,
                             information, sizeof(information),
                             &informationLength))
        return -EINVAL;

    int ret = 0;
    pthread_mutex_lock(&mutex);
    if ((kiss == NULL) || !txAllowedNow()) {
        ret = -EPERM;
    } else if (kiss->txCount >= HOSTLINK_KISS_QUEUE_FRAMES) {
        ret = -EBUSY;
    } else {
        const size_t slot = (kiss->txRead + kiss->txCount)
                          % HOSTLINK_KISS_QUEUE_FRAMES;
        memcpy(kiss->tx[slot].data, frame, length);
        kiss->tx[slot].length = (uint16_t)length;
        kiss->txCount++;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

static void bridgeStatus(uint8_t *resp, size_t *respLen)
{
    pthread_mutex_lock(&mutex);
    resp[0] = 0;
    memset(resp + 1, 0, HOSTLINK_KISS_STATUS_BYTES - 1);
    if (kiss != NULL) {
        resp[0] = kiss->started ? HOSTLINK_KISS_STARTED : 0;
        putLe32(resp + 1, kiss->received);
        putLe32(resp + 5, kiss->dropped);
        putLe32(resp + 9, kiss->sent);
    }
    pthread_mutex_unlock(&mutex);

    if (txAllowedNow())
        resp[0] |= HOSTLINK_KISS_TX_ALLOWED;
    *respLen = HOSTLINK_KISS_STATUS_BYTES;
}

int hostlink_kissCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen)
{
    if (len < 1)
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_KISS_START:
            return (len == 1) ? startBridge() : -EINVAL;
        case HOSTLINK_KISS_STOP:
            if (len != 1)
                return -EINVAL;
            hostlink_kissEventsOff();
            return 0;
        case HOSTLINK_KISS_SEND:
            return sendFrame(arg + 1, len - 1);
        case HOSTLINK_KISS_STATUS:
            if (len != 1)
                return -EINVAL;
            bridgeStatus(resp, respLen);
            return 0;
        default:
            return -ENOTSUP;
    }
}

size_t hostlink_kissEvent(uint8_t *payload)
{
    size_t length = 0;

    pthread_mutex_lock(&mutex);
    if ((kiss != NULL) && (kiss->rxCount > 0)) {
        const struct kissFrame *frame = &kiss->rx[kiss->rxRead];
        length = frame->length;
        memcpy(payload, frame->data, length);
        kiss->rxRead = (kiss->rxRead + 1) % HOSTLINK_KISS_QUEUE_FRAMES;
        kiss->rxCount--;
    }
    pthread_mutex_unlock(&mutex);

    return length;
}

void hostlink_kissRx(const struct ax25_address *destination,
                     const struct ax25_address *source,
                     const struct ax25_path *path, const uint8_t *information,
                     const size_t length)
{
    pthread_mutex_lock(&mutex);
    if ((kiss != NULL) && (kiss->rxCount < HOSTLINK_KISS_QUEUE_FRAMES)) {
        const size_t slot = (kiss->rxRead + kiss->rxCount)
                          % HOSTLINK_KISS_QUEUE_FRAMES;
        struct kissFrame *frame = &kiss->rx[slot];
        frame->length = (uint16_t)hostlink_kissPack(destination, source, path,
                                                    information, length,
                                                    frame->data,
                                                    sizeof(frame->data));
        if (frame->length > 0) {
            kiss->rxCount++;
            kiss->received++;
        }
    } else if (kiss != NULL) {
        kiss->dropped++;
    }
    pthread_mutex_unlock(&mutex);
}

bool hostlink_kissTxPending(void)
{
    pthread_mutex_lock(&mutex);
    const bool pending = (kiss != NULL) && (kiss->txCount > 0);
    pthread_mutex_unlock(&mutex);

    return pending;
}

bool hostlink_kissTakeTx(struct ax25_address *destination,
                         struct ax25_address *source, struct ax25_path *path,
                         uint8_t *information, const size_t capacity,
                         size_t *length)
{
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if ((kiss != NULL) && (kiss->txCount > 0)) {
        const struct kissFrame *frame = &kiss->tx[kiss->txRead];
        kiss->txRead = (kiss->txRead + 1) % HOSTLINK_KISS_QUEUE_FRAMES;
        kiss->txCount--;
        taken = hostlink_kissUnpack(frame->data, frame->length, destination,
                                    source, path, information, capacity,
                                    length);
        if (taken)
            kiss->sent++;
    }
    pthread_mutex_unlock(&mutex);

    return taken;
}

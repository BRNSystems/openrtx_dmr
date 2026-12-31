/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ook_rx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "core/utils.h"

#define PRESET_REPEATS 5 ///< Of a preset made from a code heard.

/**
 * All that is kept.
 */
struct ookList {
    struct ookHeard entries[OOK_RX_MAX];   ///< Devices, last heard first.
    int16_t times[OOK_RX_TIMES];           ///< Ring of the last times.
    int16_t unknown[OOK_RX_UNKNOWN_TIMES]; ///< Last unknown frame.
    int16_t *samples;                      ///< Ring, NULL without a capture.
    struct ookSignal signal;               ///< Of the last block.
    uint32_t generation;                   ///< Messages added.
    uint32_t timesEnd;                     ///< Times written.
    uint32_t samplesEnd;                   ///< Samples written.
    uint32_t readTick;                     ///< Last read of samples, ms.
    uint32_t rollingTick;                  ///< Last rolling code, ms.
    size_t count;                          ///< Entries used.
    size_t unknownCount;                   ///< Times in unknown.
    bool rolling;                          ///< rollingTick is there.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct ookList *list;

int ookRx_open(void)
{
    struct ookList *fresh = calloc(1, sizeof(*fresh));

    pthread_mutex_lock(&mutex);
    list = fresh;
    pthread_mutex_unlock(&mutex);

    return (fresh != NULL) ? 0 : -ENOMEM;
}

void ookRx_close(void)
{
    pthread_mutex_lock(&mutex);
    struct ookList *old = list;
    list = NULL;
    pthread_mutex_unlock(&mutex);

    if (old != NULL)
        free(old->samples);
    free(old);
}

int ookRx_clear(void)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        list->count = 0;
        list->unknownCount = 0;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

/*
 * Put a message first in the list. With the mutex, the list is there.
 */
static bool add(const struct ookMessage *message, const uint32_t tick)
{
    size_t place = 0;

    while ((place < list->count)
           && !ookMessage_sameDevice(&list->entries[place].message, message))
        place++;

    struct ookHeard heard = { .message = *message, .tick = tick, .repeats = 1 };
    bool fresh = true;
    if (place < list->count) {
        const struct ookHeard *before = &list->entries[place];
        fresh = (tick - before->tick) >= OOK_RX_NEW_MS;
        heard.repeats = before->repeats;
        if (heard.repeats < UINT16_MAX)
            heard.repeats++;
    } else if (list->count < OOK_RX_MAX) {
        list->count++;
    } else {
        place = OOK_RX_MAX - 1U;
    }

    memmove(&list->entries[1], &list->entries[0],
            place * sizeof(list->entries[0]));
    list->entries[0] = heard;
    list->generation++;
    return fresh;
}

/*
 * Whether a rolling code was heard lately. With the mutex.
 */
static bool nearRolling(const uint32_t tick)
{
    return list->rolling && ((tick - list->rollingTick) < OOK_RX_NEW_MS);
}

/*
 * A rolling code came: what looked like a fixed code shortly before may have
 * been a piece of it. With the mutex.
 */
static void noteRolling(const uint32_t tick)
{
    size_t kept = 0;

    for (size_t i = 0; i < list->count; i++) {
        const struct ookHeard *heard = &list->entries[i];
        const uint8_t kind = heard->message.kind;

        if (((kind == OOK_KIND_REMOTE) || (kind == OOK_KIND_UNKNOWN))
            && ((tick - heard->tick) < OOK_RX_NEW_MS))
            continue;
        list->entries[kept] = *heard;
        kept++;
    }
    list->count = kept;
    list->unknownCount = 0;
    list->rolling = true;
    list->rollingTick = tick;
}

bool ookRx_add(const struct ookMessage *message, const uint32_t tick)
{
    bool fresh = false;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        if (message->kind == OOK_KIND_ROLLING)
            noteRolling(tick);
        if ((message->kind != OOK_KIND_REMOTE) || !nearRolling(tick))
            fresh = add(message, tick);
    }
    pthread_mutex_unlock(&mutex);

    return fresh;
}

bool ookRx_addUnknown(const struct ookTrain *frame, const uint32_t tick)
{
    const struct ookMessage message = {
        .kind = OOK_KIND_UNKNOWN,
        .id = frame->count / 2U,
        .humidity = OOK_NO_HUMIDITY,
    };
    bool fresh = false;

    pthread_mutex_lock(&mutex);
    if ((list != NULL) && !nearRolling(tick)) {
        size_t count = frame->count;
        if (count > OOK_RX_UNKNOWN_TIMES)
            count = OOK_RX_UNKNOWN_TIMES;
        memcpy(list->unknown, frame->times, count * sizeof(int16_t));
        list->unknownCount = count;
        fresh = add(&message, tick);
    }
    pthread_mutex_unlock(&mutex);

    return fresh;
}

static void push(int16_t *ring, const size_t size, uint32_t *end,
                 const int16_t *in, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        ring[(*end + i) % size] = in[i];
    *end += count;
}

void ookRx_pushTimes(const int16_t *times, const size_t count,
                     const struct ookSignal *signal)
{
    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        list->signal = *signal;
        push(list->times, OOK_RX_TIMES, &list->timesEnd, times, count);
    }
    pthread_mutex_unlock(&mutex);
}

void ookRx_pushSamples(const int16_t *samples, const size_t count,
                       const uint32_t tick)
{
    pthread_mutex_lock(&mutex);
    if ((list != NULL) && (list->samples != NULL)) {
        if ((tick - list->readTick) > OOK_RX_CAPTURE_MS) {
            free(list->samples);
            list->samples = NULL;
        } else {
            push(list->samples, OOK_RX_SAMPLES, &list->samplesEnd, samples,
                 count);
        }
    }
    pthread_mutex_unlock(&mutex);
}

int ookRx_get(const size_t index, struct ookHeard *heard)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        ret = -ENOENT;
        if (index < list->count) {
            *heard = list->entries[index];
            ret = 0;
        }
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

int ookRx_unknown(const size_t first, int16_t *times, const size_t max)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        size_t count = (first < list->unknownCount) ?
                           (list->unknownCount - first) :
                           0;
        if (count > max)
            count = max;
        memcpy(times, &list->unknown[(count > 0) ? first : 0],
               count * sizeof(int16_t));
        ret = (int)count;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

int ookRx_status(struct ookRxStatus *status)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        status->signal = list->signal;
        status->generation = list->generation;
        status->times = list->timesEnd;
        status->samples = list->samplesEnd;
        status->count = (uint8_t)list->count;
        status->capture = list->samples != NULL;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

uint32_t ookRx_generation(void)
{
    pthread_mutex_lock(&mutex);
    const uint32_t generation = (list != NULL) ? list->generation : 0;
    pthread_mutex_unlock(&mutex);

    return generation;
}

int ookRx_capture(const bool on, const uint32_t tick)
{
    int16_t *fresh = NULL;
    int ret = -EPERM;

    if (on) {
        fresh = malloc(OOK_RX_SAMPLES * sizeof(int16_t));
        if (fresh == NULL)
            return -ENOMEM;
    }

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        int16_t *old = list->samples;
        list->samples = fresh;
        list->samplesEnd = 0;
        list->readTick = tick;
        fresh = old;
        ret = 0;
    }
    pthread_mutex_unlock(&mutex);

    free(fresh);
    return ret;
}

int ookRx_read(const bool samples, uint32_t *position, int16_t *out,
               const size_t max, const uint32_t tick)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if ((list != NULL) && samples && (list->samples == NULL)) {
        ret = -ENOENT;
    } else if (list != NULL) {
        const int16_t *ring = samples ? list->samples : list->times;
        const uint32_t size = samples ? OOK_RX_SAMPLES : OOK_RX_TIMES;
        const uint32_t end = samples ? list->samplesEnd : list->timesEnd;

        if (samples)
            list->readTick = tick;
        // From the future: of a mode or a capture that was started again
        if (*position > end)
            *position = end;
        if ((end - *position) > size)
            *position = end - size;

        size_t count = end - *position;
        if (count > max)
            count = max;
        for (size_t i = 0; i < count; i++)
            out[i] = ring[(*position + i) % size];
        ret = (int)count;
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

bool ookRx_toRemote(const struct ookMessage *message,
                    struct ook_remote_profile *remote)
{
    if (message->kind != OOK_KIND_REMOTE)
        return false;

    memset(remote, 0, sizeof(*remote));
    remote->code = message->id;
    remote->pulse_us = message->pulse_us;
    remote->protocol = message->protocol;
    remote->argument = message->argument;
    remote->extra = message->extra;
    remote->repeats = PRESET_REPEATS;
    remote->configured = true;
    return true;
}

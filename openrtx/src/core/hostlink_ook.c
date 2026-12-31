/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_ook.h"

#include <errno.h>
#include <string.h>

#include "core/ook_rx.h"
#include "core/utils.h"
#include "interfaces/delays.h"

#define STATUS_BYTES 19U
#define HEARD_BYTES 21U

static int readStatus(uint8_t *resp, size_t *respLen)
{
    struct ookRxStatus status;
    const int ret = ookRx_status(&status);

    if (ret < 0)
        return ret;

    putLe16(resp, status.signal.noise);
    putLe16(resp + 2, (uint16_t)status.signal.level);
    resp[4] = status.signal.carrier ? 1U : 0U;
    resp[5] = status.capture ? 1U : 0U;
    resp[6] = status.count;
    putLe32(resp + 7, status.generation);
    putLe32(resp + 11, status.times);
    putLe32(resp + 15, status.samples);
    *respLen = STATUS_BYTES;
    return 0;
}

static int readHeard(const uint8_t index, uint8_t *resp, size_t *respLen)
{
    struct ookHeard heard;
    const int ret = ookRx_get(index, &heard);

    if (ret < 0)
        return ret;

    const struct ookMessage *m = &heard.message;
    putLe32(resp, (uint32_t)getTick() - heard.tick);
    putLe16(resp + 4, heard.repeats);
    resp[6] = m->kind;
    resp[7] = m->flags;
    putLe32(resp + 8, m->id);
    putLe16(resp + 12, (uint16_t)m->temperature);
    putLe16(resp + 14, m->pulse_us);
    resp[16] = m->channel;
    resp[17] = m->humidity;
    resp[18] = m->protocol;
    resp[19] = m->argument;
    resp[20] = m->extra;

    char *text = (char *)resp + HEARD_BYTES;
    ookMessage_describe(m, text, OOK_RX_TEXT_SIZE);
    *respLen = HEARD_BYTES + strlen(text);
    return 0;
}

/*
 * Numbers to bytes. The response is not aligned for the numbers.
 */
static void putNumbers(uint8_t *resp, const int16_t *in, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        putLe16(resp + (2U * i), (uint16_t)in[i]);
}

static int readUnknown(const size_t first, uint8_t *resp, size_t *respLen)
{
    int16_t times[HOSTLINK_OOK_READ_MAX];
    const int count = ookRx_unknown(first, times, HOSTLINK_OOK_READ_MAX);

    if (count < 0)
        return count;

    putNumbers(resp, times, count);
    *respLen = 2U * (size_t)count;
    return 0;
}

static int readRing(const bool samples, uint32_t position, uint8_t *resp,
                    size_t *respLen)
{
    int16_t numbers[HOSTLINK_OOK_READ_MAX];
    const int count = ookRx_read(samples, &position, numbers,
                                 HOSTLINK_OOK_READ_MAX, (uint32_t)getTick());

    if (count < 0)
        return count;

    putLe32(resp, position);
    putNumbers(resp + 4, numbers, count);
    *respLen = 4U + (2U * (size_t)count);
    return 0;
}

int hostlink_ookCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    // Bytes after the operation, by operation
    static const uint8_t lengths[] = { 0, 1, 2, 0, 0, 4, 4, 0 };

    if ((len < 1U) || (arg[0] >= ARRAY_SIZE(lengths))
        || (len != (1U + lengths[arg[0]])))
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_OOK_STATUS:
            return readStatus(resp, respLen);
        case HOSTLINK_OOK_HEARD:
            return readHeard(arg[1], resp, respLen);
        case HOSTLINK_OOK_UNKNOWN:
            return readUnknown(getLe16(arg + 1), resp, respLen);
        case HOSTLINK_OOK_START:
            return ookRx_capture(true, (uint32_t)getTick());
        case HOSTLINK_OOK_STOP:
            return ookRx_capture(false, (uint32_t)getTick());
        case HOSTLINK_OOK_SAMPLES:
            return readRing(true, getLe32(arg + 1), resp, respLen);
        case HOSTLINK_OOK_TIMES:
            return readRing(false, getLe32(arg + 1), resp, respLen);
        default:
            return ookRx_clear();
    }
}

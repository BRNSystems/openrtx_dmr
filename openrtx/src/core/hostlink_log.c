/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <string.h>
#include "core/hostlink_log.h"
#include "core/state.h"
#include "core/utils.h"

#ifdef CONFIG_EVENT_LOG

#include "core/eventlog.h"

#define INFO_BYTES 13 ///< HOSTLINK_LOG_INFO response.
#define READ_BATCH 4  ///< Records read from the log at a time.
#define RECORD_BYTES sizeof(struct eventRecord)

static bool events;       ///< HOSTLINK_EVT_LOG on.
static uint32_t lastSent; ///< eventlog_appended() at the last event.

static int logInfo(uint8_t *resp, size_t *respLen)
{
    putLe32(resp, eventlog_count());
    putLe32(resp + 4, eventlog_appended());
    putLe32(resp + 8, eventlog_dropped());
    resp[12] = state.settings.event_log;
    *respLen = INFO_BYTES;

    return 0;
}

/*
 * Count u8, then the records as stored; read in small batches, resp is not
 * aligned for the record's fields.
 */
static int logRead(const uint8_t *arg, const size_t len, uint8_t *resp,
                   size_t *respLen)
{
    if (len != 5)
        return -EINVAL;

    const size_t first = getLe32(arg);
    size_t want = arg[4];
    if ((want == 0) || (want > HOSTLINK_LOG_READ_MAX))
        return -EINVAL;

    struct eventRecord recs[READ_BATCH];
    size_t got = 0;

    while (got < want) {
        size_t n = want - got;
        if (n > READ_BATCH)
            n = READ_BATCH;

        size_t read = eventlog_read(first + got, recs, n);
        memcpy(resp + 1 + (got * RECORD_BYTES), recs, read * RECORD_BYTES);
        got += read;
        if (read < n)
            break;
    }

    resp[0] = got;
    *respLen = 1 + (got * RECORD_BYTES);
    return 0;
}

static int logHeard(uint8_t *resp, size_t *respLen)
{
    struct eventRecord recs[EVENTLOG_HEARD_MAX];
    const size_t n = eventlog_lastHeard(recs, EVENTLOG_HEARD_MAX);

    resp[0] = n;
    memcpy(resp + 1, recs, n * RECORD_BYTES);
    *respLen = 1 + (n * RECORD_BYTES);
    return 0;
}

static int logEnable(const uint8_t *arg, const size_t len)
{
    if ((len != 1) || (arg[0] > 1))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state.settings.event_log = arg[0];
    pthread_mutex_unlock(&state_mutex);
    eventlog_setEnabled(arg[0] != 0);

    return 0;
}

static int logEvents(const uint8_t *arg, const size_t len)
{
    if ((len != 1) || (arg[0] > 1))
        return -EINVAL;

    events = arg[0] != 0;
    lastSent = eventlog_appended();
    return 0;
}

int hostlink_logCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t *opArg = arg + 1;
    const size_t opLen = len - 1;

    switch (arg[0]) {
        case HOSTLINK_LOG_INFO:
            return (opLen == 0) ? logInfo(resp, respLen) : -EINVAL;
        case HOSTLINK_LOG_READ:
            return logRead(opArg, opLen, resp, respLen);
        case HOSTLINK_LOG_HEARD:
            return (opLen == 0) ? logHeard(resp, respLen) : -EINVAL;
        case HOSTLINK_LOG_CLEAR:
            return (opLen == 0) ? eventlog_clear() : -EINVAL;
        case HOSTLINK_LOG_ENABLE:
            return logEnable(opArg, opLen);
        case HOSTLINK_LOG_EVENTS:
            return logEvents(opArg, opLen);
        default:
            return -EINVAL;
    }
}

size_t hostlink_logEvent(uint8_t *payload)
{
    if (events == false)
        return 0;

    const uint32_t appended = eventlog_appended();
    if (appended == lastSent)
        return 0;

    struct eventRecord rec;
    if (eventlog_latest(&rec) == false)
        return 0;

    lastSent = appended;
    putLe32(payload, appended);
    memcpy(payload + 4, &rec, RECORD_BYTES);
    return 4 + RECORD_BYTES;
}

void hostlink_logEventsOff(void)
{
    events = false;
}

#else  // CONFIG_EVENT_LOG

int hostlink_logCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    (void)arg;
    (void)len;
    (void)resp;
    *respLen = 0;
    return -ENOTSUP;
}

size_t hostlink_logEvent(uint8_t *payload)
{
    (void)payload;
    return 0;
}

void hostlink_logEventsOff(void)
{
}

#endif // CONFIG_EVENT_LOG

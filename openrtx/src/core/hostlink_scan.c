/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_scan.h"
#include "core/event.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/utils.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>

#ifdef CONFIG_SCAN

#include "core/scan.h"
#include "core/scan_skip.h"

#define SETTINGS_BYTES 27 ///< Of HOSTLINK_SCAN_SETTINGS_GET and _SET.
#define GUARD_AT 14       ///< Offset of the guard time in them.
#define LISTEN_AT 16      ///< Offset of the listen times in them.
#define ON_STOP_AT (LISTEN_AT + 2 * SCAN_LISTEN_SLOTS)
#define PRIORITY_BYTES 3  ///< Of HOSTLINK_SCAN_PRIORITY_GET and _SET.
#define NO_CHANNEL 0xFFFF ///< No priority channel, on the wire.
#define MHZ 1000000

static uint8_t sentGeneration;

static bool inBand(const uint32_t freq)
{
    const hwInfo_t *hw = platform_getHwInfo();
    const bool vhf = hw->vhf_band && (freq >= hw->vhf_minFreq * MHZ)
                  && (freq <= hw->vhf_maxFreq * MHZ);
    const bool uhf = hw->uhf_band && (freq >= hw->uhf_minFreq * MHZ)
                  && (freq <= hw->uhf_maxFreq * MHZ);

    return vhf || uhf;
}

static bool edgeOk(const uint32_t edge)
{
    return (edge == 0) || inBand(edge);
}

/*
 * A time in ms as a setting in unit ms, or -ERANGE.
 */
static int timeSetting(const uint16_t ms, const uint16_t min,
                       const uint16_t max, const uint16_t unit)
{
    if ((ms < min) || (ms > max) || ((ms % unit) != 0))
        return -ERANGE;

    return ms / unit;
}

/*
 * The status, from state.scanReport: the state mutex is held.
 */
static void putStatus(uint8_t *p)
{
    const struct scanReport *r = &state.scanReport;

    p[0] = r->state;
    p[1] = r->flags;
    putLe32(p + 2, r->position);
    putLe16(p + 6, r->channel);
    putLe32(p + 8, r->rxFrequency);
    p[12] = r->deleted;
    p[13] = scanSkip_count();
}

static int request(const uint32_t req)
{
    return ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SCAN, req)) ? 0 :
                                                                        -EBUSY;
}

static int opStart(const uint8_t *arg, const size_t len)
{
    if ((len != 1) && (len != 9))
        return -EINVAL;

    const uint8_t list = arg[0];
    if ((list > 1) || ((list == 0) && (len != 1)))
        return -EINVAL;

    const uint8_t ready = (list == 0) ? SCAN_REPORT_MEM_OK : SCAN_REPORT_VFO_OK;
    const uint32_t req = (list == 0) ? SCAN_REQUEST_START_MEM :
                                       SCAN_REQUEST_START_VFO;
    uint32_t lower = 0;
    uint32_t upper = 0;
    if (len == 9) {
        lower = getLe32(arg + 1);
        upper = getLe32(arg + 5);
        if ((edgeOk(lower) == false) || (edgeOk(upper) == false))
            return -ERANGE;
    }

    if (platform_getPttStatus() || rtx_isTransmitting())
        return -EBUSY;

    pthread_mutex_lock(&state_mutex);
    int ret = 0;
    if (state.scanReport.state != SCAN_REPORT_IDLE)
        ret = -EBUSY;
    else if ((state.scanReport.flags & ready) == 0)
        ret = -EPERM;
    else if (len == 9) {
        state.settings.scanLower = lower;
        state.settings.scanUpper = upper;
    }
    pthread_mutex_unlock(&state_mutex);

    return (ret < 0) ? ret : request(req);
}

static int opRunning(const uint32_t req)
{
    pthread_mutex_lock(&state_mutex);
    const bool running = (state.scanReport.state != SCAN_REPORT_IDLE);
    pthread_mutex_unlock(&state_mutex);

    return running ? request(req) : -EPERM;
}

static int opSkip(const uint8_t op, const uint8_t *arg, const size_t len,
                  uint8_t *resp, size_t *respLen)
{
    const size_t want = (op == HOSTLINK_SCAN_SKIP_SET) ? 3 : 2;
    if (len != want)
        return -EINVAL;

    const uint16_t channel = getLe16(arg);
    if ((op == HOSTLINK_SCAN_SKIP_SET) && (arg[2] > 1))
        return -EINVAL;

    int ret = 0;
    pthread_mutex_lock(&state_mutex);
    if (op == HOSTLINK_SCAN_SKIP_SET) {
        ret = scanSkip_set(channel, arg[2] == 1);
    } else {
        resp[0] = scanSkip_get(channel) ? 1 : 0;
        *respLen = 1;
    }
    pthread_mutex_unlock(&state_mutex);

    return ret;
}

static void settingsGet(uint8_t *resp, size_t *respLen)
{
    pthread_mutex_lock(&state_mutex);
    const settings_t *s = &state.settings;
    resp[0] = s->scanResume;
    resp[1] = s->scanPtt;
    putLe16(resp + 2, s->scanHang * SCAN_SETTING_STEP_MS);
    putLe16(resp + 4, s->scanDwell * SCAN_SETTING_STEP_MS);
    putLe32(resp + 6, s->scanLower);
    putLe32(resp + 10, s->scanUpper);
    putLe16(resp + GUARD_AT, s->scanGuard * SCAN_TIME_UNIT_MS);
    for (size_t i = 0; i < SCAN_LISTEN_SLOTS; i++)
        putLe16(resp + LISTEN_AT + 2 * i, s->scanListen[i] * SCAN_TIME_UNIT_MS);
    resp[ON_STOP_AT] = s->scanPriorityOnStop;
    pthread_mutex_unlock(&state_mutex);

    *respLen = SETTINGS_BYTES;
}

static int settingsSet(const uint8_t *arg, const size_t len)
{
    if (len != SETTINGS_BYTES)
        return -EINVAL;

    const int hang = timeSetting(getLe16(arg + 2), SCAN_HANG_MIN_MS,
                                 SCAN_HANG_MAX_MS, SCAN_SETTING_STEP_MS);
    const int dwell = timeSetting(getLe16(arg + 4), SCAN_DWELL_MIN_MS,
                                  SCAN_DWELL_MAX_MS, SCAN_SETTING_STEP_MS);
    const int guard = timeSetting(getLe16(arg + GUARD_AT), SCAN_GUARD_MIN_MS,
                                  SCAN_GUARD_MAX_MS, SCAN_TIME_UNIT_MS);
    const uint8_t onStop = arg[ON_STOP_AT];
    int listen[SCAN_LISTEN_SLOTS];
    bool listenOk = true;
    for (size_t i = 0; i < SCAN_LISTEN_SLOTS; i++) {
        listen[i] = timeSetting(getLe16(arg + LISTEN_AT + 2 * i),
                                SCAN_LISTEN_MIN_MS, SCAN_LISTEN_MAX_MS,
                                SCAN_TIME_UNIT_MS);
        if (listen[i] < 0)
            listenOk = false;
    }
    const uint32_t lower = getLe32(arg + 6);
    const uint32_t upper = getLe32(arg + 10);

    if ((arg[0] > SCAN_RESUME_NEVER) || (arg[1] > SCAN_PTT_STAY) || (hang < 0)
        || (dwell < 0) || (guard < 0) || (listenOk == false) || (onStop > 1)
        || (edgeOk(lower) == false) || (edgeOk(upper) == false))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state.settings.scanResume = arg[0];
    state.settings.scanPtt = arg[1];
    state.settings.scanHang = hang;
    state.settings.scanDwell = dwell;
    state.settings.scanLower = lower;
    state.settings.scanUpper = upper;
    state.settings.scanGuard = guard;
    for (size_t i = 0; i < SCAN_LISTEN_SLOTS; i++)
        state.settings.scanListen[i] = listen[i];
    state.settings.scanPriorityOnStop = onStop;
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

static void priorityGet(uint8_t *resp, size_t *respLen)
{
    uint16_t channel = NO_CHANNEL;

    pthread_mutex_lock(&state_mutex);
    scan_priorityChannel(&state.settings, &channel);
    resp[2] = state.settings.scanPriorityTime;
    pthread_mutex_unlock(&state_mutex);

    putLe16(resp, channel);
    *respLen = PRIORITY_BYTES;
}

static int prioritySet(const uint8_t *arg, const size_t len)
{
    if (len != PRIORITY_BYTES)
        return -EINVAL;

    const uint16_t channel = getLe16(arg);
    const uint8_t interval = arg[2];
    if ((interval < SCAN_PRIORITY_MIN_S) || (interval > SCAN_PRIORITY_MAX_S))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state.settings.scanPriority = (channel == NO_CHANNEL) ? 0 : channel + 1;
    state.settings.scanPriorityTime = interval;
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

int hostlink_scanCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t op = arg[0];
    const uint8_t *data = arg + 1;
    const size_t dataLen = len - 1;

    // Operations without a payload
    if ((dataLen != 0)
        && ((op == HOSTLINK_SCAN_STATUS) || (op == HOSTLINK_SCAN_STOP)
            || (op == HOSTLINK_SCAN_DELETE) || (op == HOSTLINK_SCAN_SKIP_CLEAR)
            || (op == HOSTLINK_SCAN_SETTINGS_GET)
            || (op == HOSTLINK_SCAN_PRIORITY_GET)))
        return -EINVAL;

    switch (op) {
        case HOSTLINK_SCAN_STATUS:
            pthread_mutex_lock(&state_mutex);
            putStatus(resp);
            pthread_mutex_unlock(&state_mutex);
            *respLen = HOSTLINK_SCAN_STATUS_BYTES;
            return 0;
        case HOSTLINK_SCAN_START:
            return opStart(data, dataLen);
        case HOSTLINK_SCAN_STOP:
            return opRunning(SCAN_REQUEST_STOP);
        case HOSTLINK_SCAN_DELETE:
            return opRunning(SCAN_REQUEST_DELETE);
        case HOSTLINK_SCAN_SKIP_GET:
        case HOSTLINK_SCAN_SKIP_SET:
            return opSkip(op, data, dataLen, resp, respLen);
        case HOSTLINK_SCAN_SKIP_CLEAR:
            pthread_mutex_lock(&state_mutex);
            scanSkip_clear();
            pthread_mutex_unlock(&state_mutex);
            return 0;
        case HOSTLINK_SCAN_SETTINGS_GET:
            settingsGet(resp, respLen);
            return 0;
        case HOSTLINK_SCAN_SETTINGS_SET:
            return settingsSet(data, dataLen);
        case HOSTLINK_SCAN_PRIORITY_GET:
            priorityGet(resp, respLen);
            return 0;
        case HOSTLINK_SCAN_PRIORITY_SET:
            return prioritySet(data, dataLen);
        default:
            return -ENOTSUP;
    }
}

bool hostlink_scanEvent(uint8_t *payload)
{
    pthread_mutex_lock(&state_mutex);
    const uint8_t generation = state.scanReport.generation;
    const bool changed = (generation != sentGeneration);
    if (changed)
        putStatus(payload);
    pthread_mutex_unlock(&state_mutex);

    sentGeneration = generation;
    return changed;
}

#else  // CONFIG_SCAN

int hostlink_scanCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen)
{
    (void)arg;
    (void)len;
    (void)resp;
    *respLen = 0;
    return -ENOTSUP;
}

bool hostlink_scanEvent(uint8_t *payload)
{
    (void)payload;
    return false;
}

#endif // CONFIG_SCAN

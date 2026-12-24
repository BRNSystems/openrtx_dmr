/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <string.h>
#include "core/hostlink.h"
#include "core/hostlink_scope.h"
#include "core/scope.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"

#define GET_BYTES 29    ///< HOSTLINK_SCOPE_GET response.
#define SET_SHORT 3     ///< HOSTLINK_SCOPE_SET of step, bins, waterfall.
#define SET_BYTES 8     ///< HOSTLINK_SCOPE_SET of every setting.
#define SWEEP_HEADER 13 ///< Sweep payload before the levels.
#define WRAP_BYTES 6    ///< Sweep payload after the levels.

#ifdef CONFIG_BAND_SCOPE

static bool events;        ///< HOSTLINK_EVT_SCOPE on.
static bool sentAny;       ///< lastSeq holds a sweep sent.
static uint32_t lastSeq;   ///< Number of the last sweep sent.
static long long lastSent; ///< Tick of the last event.
static uint16_t period = HOSTLINK_SCOPE_EVENT_MS; ///< Between events, ms.

static size_t putSweep(uint8_t *p, const struct scopeSweep *sweep)
{
    putLe32(p, sweep->seq);
    putLe32(p + 4, sweep->first);
    putLe32(p + 8, sweep->step);
    p[12] = sweep->bins;
    memcpy(p + SWEEP_HEADER, sweep->level, sweep->bins);

    uint8_t *wrap = p + SWEEP_HEADER + sweep->bins;
    wrap[0] = sweep->wrapBin;
    wrap[1] = sweep->wrapBelow;
    putLe32(wrap + 2, (uint32_t)sweep->wrapHz);

    return SWEEP_HEADER + sweep->bins + WRAP_BYTES;
}

static int getState(uint8_t *resp, size_t *respLen)
{
    pthread_mutex_lock(&state_mutex);
    resp[0] = state.scopeActive;
    resp[1] = state.scopeListen;
    putLe32(resp + 2, state.scopeCenter);
    putLe32(resp + 6, state.scopeFreq);
    resp[10] = state.settings.scopeStep;
    resp[11] = state.settings.scopeBins;
    resp[12] = state.settings.scopeWaterfall;
    putLe32(resp + 13, scope_stepHz(state.settings.scopeStep));
    resp[17] = scope_binCount(state.settings.scopeBins);
    resp[18] = state.settings.scopeWrap;
    resp[19] = state.settings.scopeSettle;
    putLe16(resp + 20, scope_settleUs(state.settings.scopeSettle));
    resp[22] = state.settings.scopeKeepFirst;
    resp[23] = state.settings.scopeDecay;
    resp[24] = scope_decayDb(state.settings.scopeDecay);
    resp[25] = state.settings.scopeRange;
    resp[26] = (uint8_t)scope_topDbm(state.settings.scopeRange);
    putLe16(resp + 27, period);
    pthread_mutex_unlock(&state_mutex);

    *respLen = GET_BYTES;
    return 0;
}

static int startScope(const uint8_t *arg, const size_t len)
{
    if ((len != 0) && (len != 4))
        return -EINVAL;

    freq_t center = (len == 4) ? getLe32(arg) : 0;
    if ((center != 0) && !scope_inBand(center, platform_getHwInfo()))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    if (center == 0)
        center = state.channel.rx_frequency;

    return hostlink_uiRequest(HOST_REQUEST_SCOPE_START, center);
}

static int stopScope(const size_t len)
{
    if (len != 0)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    if (!state.scopeActive) {
        pthread_mutex_unlock(&state_mutex);
        return 0;
    }

    return hostlink_uiRequest(HOST_REQUEST_SCOPE_STOP, 0);
}

/*
 * The settings after step, bins and waterfall: wrap, settle, keep first,
 * decay, range.
 */
static bool variantsOk(const uint8_t *arg)
{
    return (arg[0] <= 1) && (arg[1] < scope_settleCount()) && (arg[2] <= 1)
        && (arg[3] < scope_decayCount()) && (arg[4] < scope_rangeCount());
}

static int setSettings(const uint8_t *arg, const size_t len)
{
    if ((len != SET_SHORT) && (len != SET_BYTES))
        return -EINVAL;

    if ((arg[0] >= scope_stepCount()) || (arg[1] >= scope_binCountCount())
        || (arg[2] > 1))
        return -ERANGE;
    if ((len == SET_BYTES) && !variantsOk(arg + SET_SHORT))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    if (state.scopeActive && (state.hostRequest != HOST_REQUEST_NONE)) {
        pthread_mutex_unlock(&state_mutex);
        return -EBUSY;
    }

    state.settings.scopeStep = arg[0];
    state.settings.scopeBins = arg[1];
    state.settings.scopeWaterfall = arg[2];
    if (len == SET_BYTES) {
        state.settings.scopeWrap = arg[3];
        state.settings.scopeSettle = arg[4];
        state.settings.scopeKeepFirst = arg[5];
        state.settings.scopeDecay = arg[6];
        state.settings.scopeRange = arg[7];
    }
    if (!state.scopeActive) {
        pthread_mutex_unlock(&state_mutex);
        return 0;
    }

    return hostlink_uiRequest(HOST_REQUEST_SCOPE_CONFIG, 0);
}

static int listenOn(const uint8_t *arg, const size_t len)
{
    if (len != 4)
        return -EINVAL;

    const freq_t freq = getLe32(arg);
    if ((freq != 0) && !scope_inBand(freq, platform_getHwInfo()))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    if (!state.scopeActive) {
        pthread_mutex_unlock(&state_mutex);
        return -EPERM;
    }

    return hostlink_uiRequest(HOST_REQUEST_SCOPE_LISTEN, freq);
}

static int readSweep(uint8_t *resp, size_t *respLen)
{
    struct scopeSweep sweep;

    if (rtx_getScopeSweep(&sweep) != 0)
        return -ENOENT;

    *respLen = putSweep(resp, &sweep);
    return 0;
}

static int setEvents(const uint8_t *arg, const size_t len)
{
    if (((len != 1) && (len != 3)) || (arg[0] > 1))
        return -EINVAL;

    uint16_t ms = (len == 3) ? getLe16(arg + 1) : 0;
    if (ms == 0)
        ms = HOSTLINK_SCOPE_EVENT_MS;
    if ((ms < HOSTLINK_SCOPE_EVENT_MIN_MS)
        || (ms > HOSTLINK_SCOPE_EVENT_MAX_MS))
        return -ERANGE;

    events = (arg[0] != 0);
    period = ms;
    sentAny = false;
    return 0;
}

int hostlink_scopeCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t *data = arg + 1;
    const size_t dataLen = len - 1;

    switch (arg[0]) {
        case HOSTLINK_SCOPE_GET:
            return (dataLen == 0) ? getState(resp, respLen) : -EINVAL;
        case HOSTLINK_SCOPE_START:
            return startScope(data, dataLen);
        case HOSTLINK_SCOPE_STOP:
            return stopScope(dataLen);
        case HOSTLINK_SCOPE_SET:
            return setSettings(data, dataLen);
        case HOSTLINK_SCOPE_LISTEN:
            return listenOn(data, dataLen);
        case HOSTLINK_SCOPE_READ:
            return (dataLen == 0) ? readSweep(resp, respLen) : -EINVAL;
        case HOSTLINK_SCOPE_EVENTS:
            return setEvents(data, dataLen);
        default:
            return -ENOTSUP;
    }
}

size_t hostlink_scopeEvent(uint8_t *payload, const long long now)
{
    struct scopeSweep sweep;

    if (!events || ((now - lastSent) < period))
        return 0;
    if (rtx_getScopeSweep(&sweep) != 0)
        return 0;
    if (sentAny && (sweep.seq == lastSeq))
        return 0;

    sentAny = true;
    lastSeq = sweep.seq;
    lastSent = now;
    return putSweep(payload, &sweep);
}

void hostlink_scopeEventsOff(void)
{
    events = false;
}

#else  // CONFIG_BAND_SCOPE

int hostlink_scopeCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen)
{
    (void)arg;
    (void)len;
    (void)resp;
    *respLen = 0;
    return -ENOTSUP;
}

size_t hostlink_scopeEvent(uint8_t *payload, const long long now)
{
    (void)payload;
    (void)now;
    return 0;
}

void hostlink_scopeEventsOff(void)
{
}

#endif // CONFIG_BAND_SCOPE

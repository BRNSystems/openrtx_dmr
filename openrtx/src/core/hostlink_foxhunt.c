/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include "core/foxhunt.h"
#include "core/gps.h"
#include "core/hostlink.h"
#include "core/hostlink_foxhunt.h"
#include "core/rssi.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#define GET_BYTES 39            ///< HOSTLINK_FOX_GET response.
#define SET_SHORT 2             ///< HOSTLINK_FOX_SET of beep and pitch.
#define SET_BYTES 5             ///< HOSTLINK_FOX_SET of every setting.
#define NO_DISTANCE 0xFFFFFFFFU ///< Distance without both positions.
#define NO_BEARING 0xFFFFU      ///< Bearing without both positions.

#ifdef CONFIG_FOX_HUNT

static bool events;                             ///< HOSTLINK_EVT_FOX_HUNT on.
static long long lastSent;                      ///< Tick of the last event.
static uint16_t period = HOSTLINK_FOX_EVENT_MS; ///< Between events, ms.

static rssi_t squelchDbm(void)
{
#ifdef CONFIG_RSSI_CAL
    return state.settings.sqlDbm;
#else
    return rssi_sqlFromLevel(state.settings.sqlLevel);
#endif
}

/*
 * Distance and bearing from the current position to the maximum, if the
 * GPS has a fix now and had one at the maximum.
 */
static void putWay(uint8_t *p, const struct foxhunt *fox)
{
    uint32_t distance = NO_DISTANCE;
    uint16_t bearing = NO_BEARING;

#ifdef CONFIG_GPS
    const gps_t *gps = &state.gps_data;
    if (fox->hasMaxPos && gps_hasPosition(gps)) {
        distance = gps_distance(gps->latitude, gps->longitude, fox->maxLat,
                                fox->maxLon);
        bearing = gps_bearing(gps->latitude, gps->longitude, fox->maxLat,
                              fox->maxLon);
    }
#else
    (void)fox;
#endif

    putLe32(p, distance);
    putLe16(p + 4, bearing);
}

/*
 * The GET payload, with state_mutex held.
 */
static size_t putState(uint8_t *p)
{
    const struct foxhunt *fox = &state.fox;
    const rssi_t level = rtx_getRssi();
    const rssi_t squelch = squelchDbm();
    const uint8_t range = state.settings.foxPitch;
    uint16_t low;
    uint16_t high;

    foxhunt_pitchRange(range, &low, &high);

    p[0] = state.foxActive;
    p[1] = state.settings.foxBeep;
    p[2] = range;
    putLe16(p + 3, (uint16_t)(int16_t)level);
    p[5] = (uint8_t)(int8_t)squelch;
    putLe16(p + 6, foxhunt_pitch(level, squelch,
                                 foxhunt_topDbm(state.settings.foxTop), range));
    putLe16(p + 8, low);
    putLe16(p + 10, high);
    p[12] = fox->hasMax;
    putLe16(p + 13, (uint16_t)(int16_t)fox->max);
    p[15] = fox->hasMaxPos;
    putLe32(p + 16, (uint32_t)fox->maxLat);
    putLe32(p + 20, (uint32_t)fox->maxLon);
    putWay(p + 24, fox);
    p[30] = state.settings.foxVolume;
    p[31] = foxhunt_volume(state.settings.foxVolume);
    p[32] = state.settings.foxTop;
    p[33] = (uint8_t)(int8_t)foxhunt_topDbm(state.settings.foxTop);
    p[34] = state.settings.foxPeriod;
    putLe16(p + 35, foxhunt_periodMs(state.settings.foxPeriod));
    putLe16(p + 37, period);

    return GET_BYTES;
}

static int getState(uint8_t *resp, size_t *respLen)
{
    pthread_mutex_lock(&state_mutex);
    *respLen = putState(resp);
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

static int startFox(void)
{
    pthread_mutex_lock(&state_mutex);
    if (state.foxActive) {
        foxhunt_reset(&state.fox);
        pthread_mutex_unlock(&state_mutex);
        return 0;
    }

    return hostlink_uiRequest(HOST_REQUEST_FOX_START, 0);
}

static int stopFox(void)
{
    pthread_mutex_lock(&state_mutex);
    if (!state.foxActive) {
        pthread_mutex_unlock(&state_mutex);
        return 0;
    }

    return hostlink_uiRequest(HOST_REQUEST_FOX_STOP, 0);
}

static int resetMax(void)
{
    pthread_mutex_lock(&state_mutex);
    foxhunt_reset(&state.fox);
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

static int setSettings(const uint8_t *arg, const size_t len)
{
    if ((len != SET_SHORT) && (len != SET_BYTES))
        return -EINVAL;
    if ((arg[0] > 1) || (arg[1] >= foxhunt_pitchRangeCount()))
        return -ERANGE;
    if ((len == SET_BYTES)
        && ((arg[2] >= foxhunt_volumeCount()) || (arg[3] >= foxhunt_topCount())
            || (arg[4] >= foxhunt_periodCount())))
        return -ERANGE;

    pthread_mutex_lock(&state_mutex);
    state.settings.foxBeep = arg[0];
    state.settings.foxPitch = arg[1];
    if (len == SET_BYTES) {
        state.settings.foxVolume = arg[2];
        state.settings.foxTop = arg[3];
        state.settings.foxPeriod = arg[4];
    }
    pthread_mutex_unlock(&state_mutex);

    return 0;
}

static int setEvents(const uint8_t *arg, const size_t len)
{
    if (((len != 1) && (len != 3)) || (arg[0] > 1))
        return -EINVAL;

    uint16_t ms = (len == 3) ? getLe16(arg + 1) : 0;
    if (ms == 0)
        ms = HOSTLINK_FOX_EVENT_MS;
    if ((ms < HOSTLINK_FOX_EVENT_MIN_MS) || (ms > HOSTLINK_FOX_EVENT_MAX_MS))
        return -ERANGE;

    events = (arg[0] != 0);
    period = ms;
    return 0;
}

int hostlink_foxCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t *data = arg + 1;
    const size_t dataLen = len - 1;

    // Operations without a payload refuse one
    if ((arg[0] != HOSTLINK_FOX_SET) && (arg[0] != HOSTLINK_FOX_EVENTS)
        && (dataLen != 0))
        return -EINVAL;

    switch (arg[0]) {
        case HOSTLINK_FOX_GET:
            return getState(resp, respLen);
        case HOSTLINK_FOX_START:
            return startFox();
        case HOSTLINK_FOX_STOP:
            return stopFox();
        case HOSTLINK_FOX_RESET:
            return resetMax();
        case HOSTLINK_FOX_SET:
            return setSettings(data, dataLen);
        case HOSTLINK_FOX_EVENTS:
            return setEvents(data, dataLen);
        default:
            return -ENOTSUP;
    }
}

size_t hostlink_foxEvent(uint8_t *payload, const long long now)
{
    if (!events || ((now - lastSent) < period))
        return 0;

    pthread_mutex_lock(&state_mutex);
    size_t len = 0;
    if (state.foxActive)
        len = putState(payload);
    pthread_mutex_unlock(&state_mutex);

    if (len > 0)
        lastSent = now;

    return len;
}

void hostlink_foxEventsOff(void)
{
    events = false;
}

#else  // CONFIG_FOX_HUNT

int hostlink_foxCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    (void)arg;
    (void)len;
    (void)resp;
    *respLen = 0;
    return -ENOTSUP;
}

size_t hostlink_foxEvent(uint8_t *payload, const long long now)
{
    (void)payload;
    (void)now;
    return 0;
}

void hostlink_foxEventsOff(void)
{
}

#endif // CONFIG_FOX_HUNT

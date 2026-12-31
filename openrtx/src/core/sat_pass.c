/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sat_pass.h"
#include <math.h>
#include <string.h>

#define DEG_RAD 0.01745329252f
#define MICRODEG_RAD (DEG_RAD * 1e-6f)
#define TWO_PI_D 6.283185307179586
#define SECONDS_PER_DAY 86400.0
#define MINUTES_PER_DAY 1440.0

// WGS84 ellipsoid
#define EARTH_KM 6378.137f
#define EARTH_ECC2 0.00669438f

/*
 * Greenwich mean sidereal time: Meeus, Astronomical Algorithms, formula
 * 12.4 without the terms of the century, in turns and turns per day.
 */
#define SIDEREAL_J2000 (280.46061837 / 360.0)
#define SIDEREAL_RATE (360.98564736629 / 360.0)
#define J2000_DAYS 0.5              ///< Noon of 2000-01-01.
#define EARTH_ROTATION 7.292115e-5f ///< Radians per second.
#define LIGHT_KM_S 299792.458f

#define STEP_S 60U          ///< Between looks near and above the horizon.
#define STEP_LOW_S 180U     ///< While it is far below.
#define LOW_ELEVATION (-20.0f)
#define BACK_MAX_S 14400U   ///< To the rise of one in sight, at most.
#define LENGTH_MAX_S 28800U ///< A pass, at most: then it is cut.

void satPass_observer(struct satObserver *observer, const int32_t latitude,
                      const int32_t longitude, const int16_t altitude)
{
    const float lat = (float)latitude * MICRODEG_RAD;
    const float lon = (float)longitude * MICRODEG_RAD;
    const float height = (float)altitude / 1000.0f;

    observer->sinLat = sinf(lat);
    observer->cosLat = cosf(lat);
    observer->sinLon = sinf(lon);
    observer->cosLon = cosf(lon);

    const float n =
        EARTH_KM
        / sqrtf(1.0f - (EARTH_ECC2 * observer->sinLat * observer->sinLat));
    const float across = (n + height) * observer->cosLat;
    observer->position[0] = across * observer->cosLon;
    observer->position[1] = across * observer->sinLon;
    observer->position[2] = ((n * (1.0f - EARTH_ECC2)) + height)
                          * observer->sinLat;
}

int satPass_prepare(struct satellite *sat, const struct tle *tle)
{
    sat->epoch = tle->epoch;
    return sgp4_init(&sat->orbit, tle);
}

static float degrees(const float radians)
{
    return radians / DEG_RAD;
}

int satPass_look(const struct satellite *sat,
                 const struct satObserver *observer, const uint32_t time,
                 struct satLook *look)
{
    const double days = (double)time / SECONDS_PER_DAY;
    struct sgp4State s;

    const int ret = sgp4_propagate(&sat->orbit,
                                   (days - sat->epoch) * MINUTES_PER_DAY, &s);
    if (ret < 0)
        return ret;

    // Turn the axes with the Earth, and see its rotation in the velocity
    const double turns = SIDEREAL_J2000 + (SIDEREAL_RATE * (days - J2000_DAYS));
    const float theta = (float)((turns - floor(turns)) * TWO_PI_D);
    const float sinT = sinf(theta);
    const float cosT = cosf(theta);
    const float x = (cosT * s.position[0]) + (sinT * s.position[1]);
    const float y = (cosT * s.position[1]) - (sinT * s.position[0]);
    const float vx = (cosT * s.velocity[0]) + (sinT * s.velocity[1])
                   + (EARTH_ROTATION * y);
    const float vy = (cosT * s.velocity[1]) - (sinT * s.velocity[0])
                   - (EARTH_ROTATION * x);

    const float dx = x - observer->position[0];
    const float dy = y - observer->position[1];
    const float dz = s.position[2] - observer->position[2];
    const float range = sqrtf((dx * dx) + (dy * dy) + (dz * dz));

    // East, north and up at the place
    const float out = (observer->cosLon * dx) + (observer->sinLon * dy);
    const float east = (observer->cosLon * dy) - (observer->sinLon * dx);
    const float north = (observer->cosLat * dz) - (observer->sinLat * out);
    const float up = (observer->cosLat * out) + (observer->sinLat * dz);

    float azimuth = degrees(atan2f(east, north));
    if (azimuth < 0.0f)
        azimuth += 360.0f;

    look->azimuth = azimuth;
    look->elevation =
        degrees(atan2f(up, sqrtf((east * east) + (north * north))));
    look->range = range;
    look->rate = ((dx * vx) + (dy * vy) + (dz * s.velocity[2])) / range;
    return 0;
}

int32_t satPass_doppler(const uint32_t frequency, const float rate)
{
    return (int32_t)lroundf(-(float)frequency * rate / LIGHT_KM_S);
}

/*
 * Elevation at a time, far below the horizon once it has decayed.
 */
static float elevationAt(const struct satSearch *search, const uint32_t time,
                         struct satLook *look)
{
    if (satPass_look(search->sat, search->observer, time, look) < 0)
        look->elevation = -90.0f;

    return look->elevation;
}

/*
 * The second at which it crosses the horizon, between two times it was seen
 * on either side of it.
 */
static uint32_t crossing(const struct satSearch *search, uint32_t before,
                         uint32_t after)
{
    struct satLook look;
    const bool rises = elevationAt(search, after, &look) >= 0.0f;

    while ((after - before) > 1U) {
        const uint32_t middle = before + ((after - before) / 2U);
        if ((elevationAt(search, middle, &look) >= 0.0f) == rises)
            after = middle;
        else
            before = middle;
    }

    return after;
}

static uint16_t direction(const struct satLook *look)
{
    return (uint16_t)lroundf(look->azimuth) % 360U;
}

/*
 * The highest point between rise and set, by thirds: it has only one.
 */
static uint32_t highest(const struct satSearch *search, uint32_t low,
                        uint32_t high)
{
    struct satLook look;

    while ((high - low) > 2U) {
        const uint32_t third = (high - low) / 3U;
        const uint32_t a = low + third;
        const uint32_t b = high - third;
        if (elevationAt(search, a, &look) < elevationAt(search, b, &look))
            low = a;
        else
            high = b;
    }

    return low + ((high - low) / 2U);
}

static void fillPass(const struct satSearch *search, const uint32_t end,
                     struct satPass *pass)
{
    struct satLook look = { 0 };

    memset(pass, 0, sizeof(*pass));
    pass->start = search->rise;
    pass->end = end;
    pass->peak = highest(search, pass->start, end);

    elevationAt(search, pass->start, &look);
    pass->startAz = direction(&look);
    elevationAt(search, end, &look);
    pass->endAz = direction(&look);
    const float top = elevationAt(search, pass->peak, &look);
    pass->peakAz = direction(&look);
    pass->elevation = (uint8_t)lroundf(fmaxf(top, 0.0f));
}

void satSearch_begin(struct satSearch *search, const struct satellite *sat,
                     const struct satObserver *observer, const uint32_t from,
                     const uint32_t until)
{
    struct satLook look;

    *search = (struct satSearch){
        .sat = sat,
        .observer = observer,
        .time = from,
        .until = until,
    };

    search->elevation = elevationAt(search, from, &look);
    if (search->elevation < 0.0f)
        return;

    // In sight: go back to its rise
    uint32_t back = from;
    while (((from - back) < BACK_MAX_S) && (back > STEP_S)) {
        back -= STEP_S;
        if (elevationAt(search, back, &look) < 0.0f) {
            search->rise = crossing(search, back, back + STEP_S);
            return;
        }
    }
    search->rise = back;
}

uint8_t satSearch_step(struct satSearch *search, struct satPass *pass)
{
    struct satLook look;
    const uint32_t before = search->time;

    if ((search->rise == 0) && (before >= search->until))
        return SAT_SEARCH_END;

    search->time = before
                 + ((search->elevation < LOW_ELEVATION) ? STEP_LOW_S : STEP_S);
    search->elevation = elevationAt(search, search->time, &look);

    const bool seen = search->elevation >= 0.0f;
    if (search->rise == 0) {
        if (seen)
            search->rise = crossing(search, before, search->time);
        return SAT_SEARCH_MORE;
    }

    if (seen && ((search->time - search->rise) < LENGTH_MAX_S))
        return SAT_SEARCH_MORE;

    fillPass(search,
             seen ? search->time : crossing(search, before, search->time),
             pass);
    search->rise = 0;
    return SAT_SEARCH_PASS;
}

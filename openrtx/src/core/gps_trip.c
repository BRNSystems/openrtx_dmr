/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/gps_trip.h"
#include <pthread.h>
#include <stdbool.h>
#include <string.h>

#define SECONDS_PER_DAY 86400U
#define GAP_MAX 5U ///< Seconds between updates; a longer gap is not counted.

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct gpsTrip trip;
static int32_t lastLat;     ///< Where the counted way ends.
static int32_t lastLon;     ///< Where the counted way ends.
static uint32_t lastSecond; ///< Second of the day of the last update.
static int16_t lastAlt;     ///< Altitude up to which climb is counted.
static bool tracking;       ///< The position and second above are set.
static bool altSet;         ///< The altitude above is set.

static uint32_t secondOfDay(const datetime_t *t)
{
    return (((uint32_t)t->hour * 60U) + t->minute) * 60U + t->second;
}

static void countWay(const gps_t *gps)
{
    const uint32_t way = gps_distance(lastLat, lastLon, gps->latitude,
                                      gps->longitude);
    if (way < GPS_TRIP_STEP_M)
        return;

    trip.distance += way;
    lastLat = gps->latitude;
    lastLon = gps->longitude;
}

static void countClimb(const gps_t *gps)
{
    if (gps->fix_type != FIX_TYPE_3D) {
        altSet = false;
        return;
    }

    if (!altSet) {
        lastAlt = gps->altitude;
        altSet = true;
        return;
    }

    const int32_t change = gps->altitude - lastAlt;
    if (change >= GPS_TRIP_CLIMB_M)
        trip.climb += change;
    else if (change <= -GPS_TRIP_CLIMB_M)
        trip.descent += -change;
    else
        return;

    lastAlt = gps->altitude;
}

static void update(const gps_t *gps)
{
    if (!gps_hasPosition(gps)) {
        tracking = false;
        altSet = false;
        return;
    }

    const uint32_t now = secondOfDay(&gps->timestamp);
    if (!tracking) {
        lastLat = gps->latitude;
        lastLon = gps->longitude;
        lastSecond = now;
        tracking = true;
    }

    const uint32_t elapsed = (now + SECONDS_PER_DAY - lastSecond)
                           % SECONDS_PER_DAY;
    lastSecond = now;

    // Standing, the position and the altitude only wander
    if (gps->speed < GPS_TRIP_MOVING_KMH)
        return;

    if (elapsed <= GAP_MAX)
        trip.moving += elapsed;
    if (gps->speed > trip.topSpeed)
        trip.topSpeed = gps->speed;
    countWay(gps);
    countClimb(gps);
}

void gpsTrip_update(const gps_t *gps)
{
    pthread_mutex_lock(&mutex);
    update(gps);
    pthread_mutex_unlock(&mutex);
}

void gpsTrip_get(struct gpsTrip *out)
{
    pthread_mutex_lock(&mutex);
    *out = trip;
    pthread_mutex_unlock(&mutex);
}

void gpsTrip_reset(void)
{
    pthread_mutex_lock(&mutex);
    memset(&trip, 0, sizeof(trip));
    tracking = false;
    altSet = false;
    pthread_mutex_unlock(&mutex);
}

uint32_t gpsTrip_average(const struct gpsTrip *figures)
{
    if (figures->moving == 0)
        return 0;

    // 1 m/s is 3.6 km/h
    return (uint32_t)(((uint64_t)figures->distance * 36U) / figures->moving);
}

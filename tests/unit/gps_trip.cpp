/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/gps_trip.h"

// One ten-thousandth of a degree north is 11.1 m
static constexpr int32_t NORTH_11M = 100;

static gps_t fix()
{
    gps_t gps = {};

    gps.fix_quality = 1;
    gps.fix_type = FIX_TYPE_3D;
    gps.latitude = 48000000;
    gps.longitude = 17000000;
    gps.altitude = 200;
    return gps;
}

static void tick(gps_t &gps)
{
    if (++gps.timestamp.second == 60) {
        gps.timestamp.second = 0;
        if (++gps.timestamp.minute == 60) {
            gps.timestamp.minute = 0;
            gps.timestamp.hour = (gps.timestamp.hour + 1) % 24;
        }
    }
}

static struct gpsTrip figures()
{
    struct gpsTrip trip;

    gpsTrip_get(&trip);
    return trip;
}

TEST_CASE("A trip counts way, time and speed", "[gps][trip]")
{
    gps_t gps = fix();

    gpsTrip_reset();
    gps.speed = 40;
    gps.timestamp.hour = 23; // over midnight
    gps.timestamp.minute = 59;
    gpsTrip_update(&gps);
    for (int i = 0; i < 90; i++) {
        gps.latitude += NORTH_11M;
        gpsTrip_update(&gps); // position first, its second later
        tick(gps);
        gpsTrip_update(&gps);
    }
    gps.speed = 38;
    gpsTrip_update(&gps);

    const struct gpsTrip trip = figures();
    REQUIRE(trip.moving == 90);
    REQUIRE(trip.topSpeed == 40);
    REQUIRE(trip.distance >= 970);
    REQUIRE(trip.distance <= 1020);
    REQUIRE(gpsTrip_average(&trip) >= 388);
    REQUIRE(gpsTrip_average(&trip) <= 408);

    gpsTrip_reset();
    REQUIRE(figures().distance == 0);
    REQUIRE(figures().topSpeed == 0);
}

TEST_CASE("Standing adds nothing to a trip", "[gps][trip]")
{
    gps_t gps = fix();

    gpsTrip_reset();
    for (int i = 0; i < 100; i++) {
        gps.latitude += (i % 2) ? (4 * NORTH_11M) : (-4 * NORTH_11M);
        gps.altitude += (i % 2) ? 15 : -15;
        tick(gps);
        gpsTrip_update(&gps);
    }

    const struct gpsTrip trip = figures();
    REQUIRE(trip.distance == 0);
    REQUIRE(trip.moving == 0);
    REQUIRE(trip.climb == 0);
    REQUIRE(gpsTrip_average(&trip) == 0);
}

TEST_CASE("A trip leaves out what passed without a fix", "[gps][trip]")
{
    gps_t gps = fix();

    gpsTrip_reset();
    gps.speed = 50;
    gpsTrip_update(&gps);
    gps.fix_quality = 0;
    gpsTrip_update(&gps);
    gps.latitude += 100 * NORTH_11M;
    gps.timestamp.minute = 2;
    gps.fix_quality = 1;
    gpsTrip_update(&gps);

    REQUIRE(figures().distance == 0);
    REQUIRE(figures().moving == 0);
}

TEST_CASE("A trip counts climb and descent", "[gps][trip]")
{
    gps_t gps = fix();

    gpsTrip_reset();
    gps.speed = 5;
    gpsTrip_update(&gps);
    for (int i = 0; i < 40; i++) {
        gps.altitude += (i % 2) ? -4 : 6; // up 40 m with noise
        gpsTrip_update(&gps);
    }
    REQUIRE(figures().climb >= 30);
    REQUIRE(figures().climb <= 45);
    REQUIRE(figures().descent == 0);

    gps.altitude -= 25;
    gpsTrip_update(&gps);
    REQUIRE(figures().descent >= 15);

    // A 2D fix has no altitude of its own
    const uint32_t climb = figures().climb;
    gps.fix_type = FIX_TYPE_2D;
    gps.altitude = 900;
    gpsTrip_update(&gps);
    REQUIRE(figures().climb == climb);
}

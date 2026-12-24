/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "core/gps.h"

static constexpr int32_t MICRODEG = 1000000;
static constexpr uint32_t METRES_PER_DEG = 111195; ///< On a 6371 km sphere.

static gps_t fixAt(const int32_t lat, const int32_t lon)
{
    gps_t gps;
    memset(&gps, 0, sizeof(gps));
    gps.fix_quality = FIX_QUALITY_GPS;
    gps.latitude = lat;
    gps.longitude = lon;
    return gps;
}

static bool near(const uint32_t value, const uint32_t expected,
                 const uint32_t tolerance)
{
    return (value + tolerance >= expected) && (value <= expected + tolerance);
}

TEST_CASE("GPS distance and bearing", "[gps]")
{
    const int32_t lat = 45 * MICRODEG;
    const int32_t lon = 9 * MICRODEG;

    REQUIRE(gps_distance(lat, lon, lat, lon) == 0);
    REQUIRE(near(gps_distance(0, 0, MICRODEG, 0), METRES_PER_DEG, 20));
    REQUIRE(near(gps_distance(0, 0, 0, MICRODEG), METRES_PER_DEG, 20));
    // A degree of longitude at 45 degrees is cos(45) of one at the equator
    REQUIRE(near(gps_distance(lat, lon, lat, lon + MICRODEG), 78626, 50));
    // 100 m north
    REQUIRE(near(gps_distance(lat, lon, lat + 899, lon), 100, 1));

    REQUIRE(gps_bearing(lat, lon, lat + 1000, lon) == 0);
    REQUIRE(gps_bearing(0, 0, 0, 1000) == 90);
    REQUIRE(gps_bearing(lat, lon, lat - 1000, lon) == 180);
    REQUIRE(gps_bearing(0, 0, 0, -1000) == 270);
    REQUIRE(gps_bearing(0, 0, 1000, 1000) == 45);
    // The short way across the antimeridian is east
    REQUIRE(gps_bearing(0, 179 * MICRODEG, 0, -179 * MICRODEG) == 90);

    gps_t gps = fixAt(lat, lon);
    REQUIRE(gps_hasPosition(&gps));
    gps.fix_quality = FIX_QUALITY_ESTIMATED;
    REQUIRE_FALSE(gps_hasPosition(&gps));
    gps.fix_quality = FIX_QUALITY_NO_FIX;
    REQUIRE_FALSE(gps_hasPosition(&gps));
}

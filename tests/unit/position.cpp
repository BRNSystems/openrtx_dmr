/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/position.h"

TEST_CASE("Where the position comes from", "[position]")
{
    settings_t settings = default_settings;
    gps_t gps = {};
    struct position pos;

    REQUIRE(position_get(&pos, &gps, &settings) == POSITION_NONE);

    // On without a position it is still none
    settings.gpsFixed = 1;
    REQUIRE(position_get(&pos, &gps, &settings) == POSITION_NONE);

    settings.gpsFixedLat = -33870000;
    settings.gpsFixedLon = 151210000;
    REQUIRE(position_get(&pos, &gps, &settings) == POSITION_FIXED);
    REQUIRE(pos.source == POSITION_FIXED);
    REQUIRE(pos.latitude == -33870000);
    REQUIRE(pos.longitude == 151210000);

    // The GPS is the better one
    gps.fix_quality = FIX_QUALITY_GPS;
    gps.fix_type = FIX_TYPE_3D;
    gps.latitude = 50080000;
    gps.longitude = 14420000;
    gps.altitude = 235;
    REQUIRE(position_get(&pos, &gps, &settings) == POSITION_GPS);
    REQUIRE(pos.latitude == 50080000);
    REQUIRE(pos.altitude == 235);

    // Off: only the GPS counts
    gps.fix_quality = FIX_QUALITY_NO_FIX;
    settings.gpsFixed = 0;
    REQUIRE(position_get(&pos, &gps, &settings) == POSITION_NONE);
    REQUIRE(pos.latitude == 0);
}

TEST_CASE("What position may be sent", "[position]")
{
    settings_t settings = default_settings;
    gps_t gps = {};
    struct position pos;
    settings.gpsFixed = 1;
    settings.gpsFixedLat = 48000000;
    settings.gpsFixedLon = 17000000;

    REQUIRE(position_toSend(&pos, &gps, &settings) == POSITION_NONE);
    REQUIRE(pos.latitude == 0);

    settings.gpsFixedSend = 1;
    REQUIRE(position_toSend(&pos, &gps, &settings) == POSITION_FIXED);
    REQUIRE(pos.latitude == 48000000);

    // Allowed, but the fixed position is not in use
    settings.gpsFixed = 0;
    REQUIRE(position_toSend(&pos, &gps, &settings) == POSITION_NONE);

    gps.fix_quality = FIX_QUALITY_GPS;
    gps.fix_type = FIX_TYPE_2D;
    gps.latitude = 50080000;
    REQUIRE(position_toSend(&pos, &gps, &settings) == POSITION_GPS);
}

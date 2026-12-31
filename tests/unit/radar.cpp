/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/radar.h"

TEST_CASE("Places in the radar view", "[radar]")
{
    static const struct {
        uint32_t distance;
        uint16_t bearing;
        uint16_t up;
        bool inside;
        int16_t x;
        int16_t y;
    } CASES[] = {
        { 0, 0, 0, true, 0, 0 },         { 1000, 0, 0, true, 0, -40 },
        { 500, 90, 0, true, 20, 0 },     { 1000, 180, 0, true, 0, 40 },
        { 1000, 270, 0, true, -40, 0 },  { 1000, 90, 90, true, 0, -40 },
        { 1000, 10, 100, true, -40, 0 }, { 1000, 350, 80, true, -40, 0 },
        { 9000, 45, 0, false, 28, -28 },
    };

    for (const auto &c : CASES) {
        int16_t x = 0;
        int16_t y = 0;
        INFO(c.distance << " m, " << c.bearing << " degrees, up " << c.up);
        REQUIRE(radar_place(c.distance, c.bearing, c.up, 1000, 40, &x, &y)
                == c.inside);
        REQUIRE(x == c.x);
        REQUIRE(y == c.y);
    }
}

TEST_CASE("The range that shows a distance", "[radar]")
{
    REQUIRE(radar_range(radar_rangeFor(0)) == 500);
    REQUIRE(radar_range(radar_rangeFor(500)) == 500);
    REQUIRE(radar_range(radar_rangeFor(501)) == 1000);
    REQUIRE(radar_range(radar_rangeFor(120000)) == 200000);
    REQUIRE(radar_rangeFor(20000000) == RADAR_RANGES - 1);
}

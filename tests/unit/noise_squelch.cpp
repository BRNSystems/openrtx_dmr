/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/noise_squelch.h"

TEST_CASE("Noise squelch threshold follows the level", "[noise_squelch]")
{
    REQUIRE(noiseSql_threshold(NOISE_SQL_LEVEL_MIN) == 70);
    REQUIRE(noiseSql_threshold(NOISE_SQL_LEVEL_DEFAULT) == 43);
    REQUIRE(noiseSql_threshold(NOISE_SQL_LEVEL_MAX) == 10);

    // Out of range levels are clamped
    REQUIRE(noiseSql_threshold(0) == 70);
    REQUIRE(noiseSql_threshold(30) == 10);
}

TEST_CASE("Noise squelch opens below and closes above", "[noise_squelch]")
{
    const uint8_t th = noiseSql_threshold(NOISE_SQL_LEVEL_DEFAULT);

    SECTION("Closed")
    {
        REQUIRE(noiseSql_update(false, th, th) == false);
        REQUIRE(noiseSql_update(false, th - 1, th) == true);
        REQUIRE(noiseSql_update(false, 255, th) == false);
    }

    SECTION("Open, with hysteresis")
    {
        REQUIRE(noiseSql_update(true, th, th) == true);
        REQUIRE(noiseSql_update(true, th + NOISE_SQL_HYSTERESIS, th) == true);
        REQUIRE(noiseSql_update(true, th + NOISE_SQL_HYSTERESIS + 1, th)
                == false);
    }
}

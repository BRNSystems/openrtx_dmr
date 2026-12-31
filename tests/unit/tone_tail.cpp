/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "core/tone_tail.h"

/**
 * Degrees a tone generator gains that runs faster for the time of a shift.
 */
static double gained(const uint16_t degrees)
{
    const double hz = toneTail_shiftHz100(degrees) / 100.0;

    return 360.0 * hz * TONE_TAIL_SHIFT_MS / 1000.0;
}

TEST_CASE("Tone tail turns the tone by the degrees asked", "[fm][tail]")
{
    REQUIRE(std::fabs(gained(180) - 180.0) < 0.1);
    REQUIRE(std::fabs(gained(120) - 120.0) < 0.1);
    REQUIRE(toneTail_shiftHz100(0) == 0);
}

TEST_CASE("Tone tail stays below the voice", "[fm][tail]")
{
    // The highest CTCSS tone, 254.1 Hz
    REQUIRE((25410 + toneTail_shiftHz100(180)) < 30000);
}

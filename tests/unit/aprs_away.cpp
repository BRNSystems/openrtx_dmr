/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/aprs_away.h"

static constexpr uint32_t STEP = 50;

/**
 * Time until the radio may leave a quiet channel, or limit.
 */
static uint32_t untilLeave(struct aprsAway *a, uint32_t &now,
                           const uint32_t limit)
{
    const uint32_t start = now;
    while ((now - start) < limit) {
        now += STEP;
        if (aprsAway_mayLeave(a, true, now))
            break;
    }
    return now - start;
}

TEST_CASE("The radio leaves a channel quiet for a while", "[aprs][away]")
{
    // The ticks wrap in the middle
    uint32_t now = UINT32_MAX - 2000;
    struct aprsAway a = {};

    REQUIRE(untilLeave(&a, now, 60000) == APRS_AWAY_QUIET_MS + STEP);

    // Speech, or the PTT, begins it again
    now += STEP;
    REQUIRE_FALSE(aprsAway_mayLeave(&a, false, now));
    REQUIRE(untilLeave(&a, now, 60000) == APRS_AWAY_QUIET_MS + STEP);
}

TEST_CASE("The radio comes back", "[aprs][away]")
{
    uint32_t now = 100000;
    struct aprsAway a = {};
    untilLeave(&a, now, 60000);
    aprsAway_leave(&a, now);
    REQUIRE_FALSE(aprsAway_isOver(&a, true, false, now + STEP));

    SECTION("after the beacon")
    {
        REQUIRE_FALSE(aprsAway_isOver(&a, true, true, now + 1000));
        // Sent, so no longer due, and longer than a wait may be
        REQUIRE_FALSE(aprsAway_isOver(&a, false, true, now + 9000));
        REQUIRE(aprsAway_isOver(&a, false, false, now + 9050));
        aprsAway_back(&a);
        REQUIRE(a.state == APRS_AWAY_HOME);
        now += 9050;
        REQUIRE(untilLeave(&a, now, 60000) == APRS_AWAY_QUIET_MS + STEP);
    }
    SECTION("from a busy channel, for some time")
    {
        now += APRS_AWAY_LISTEN_MS;
        REQUIRE_FALSE(aprsAway_isOver(&a, true, false, now - STEP));
        REQUIRE(aprsAway_isOver(&a, true, false, now));
        aprsAway_back(&a);
        REQUIRE(untilLeave(&a, now, 60000) == APRS_AWAY_AGAIN_MS);
    }
    SECTION("when the beacon is no longer wanted")
    {
        REQUIRE(aprsAway_isOver(&a, false, false, now + STEP));
    }
}

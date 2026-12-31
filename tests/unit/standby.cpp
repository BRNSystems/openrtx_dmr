/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/settings.h"
#include "core/standby.h"

static constexpr long long LIMIT = 60000;

/*
 * Give the same reading until something is to be done, at most count times.
 */
static enum standbyStep feed(struct standbyWatch &watch, const bool knobOn,
                             const bool allowed, const int count,
                             const long long now = 0)
{
    for (int i = 0; i < count; i++) {
        const enum standbyStep step =
            standby_update(&watch, knobOn, allowed, now, LIMIT);
        if (step != STANDBY_NONE) {
            REQUIRE(i == (STANDBY_READINGS - 1));
            return step;
        }
    }

    return STANDBY_NONE;
}

TEST_CASE("Knob off powers down without standby", "[standby]")
{
    struct standbyWatch watch = {};

    REQUIRE(feed(watch, true, false, 100) == STANDBY_NONE);
    REQUIRE(feed(watch, false, false, 100) == STANDBY_POWER_OFF);
    REQUIRE_FALSE(watch.active);
}

TEST_CASE("Knob off and on enters and leaves standby", "[standby]")
{
    struct standbyWatch watch = {};

    REQUIRE(feed(watch, false, true, 100) == STANDBY_ENTER);
    REQUIRE(watch.active);
    REQUIRE(feed(watch, false, true, 100) == STANDBY_NONE);
    REQUIRE(feed(watch, true, true, 100) == STANDBY_LEAVE);
    REQUIRE_FALSE(watch.active);
    REQUIRE(feed(watch, true, true, 100) == STANDBY_NONE);
}

TEST_CASE("Bad knob readings change nothing", "[standby]")
{
    struct standbyWatch watch = {};
    const int few = STANDBY_READINGS - 1;

    for (int i = 0; i < 5; i++) {
        REQUIRE(feed(watch, false, true, few) == STANDBY_NONE);
        REQUIRE(feed(watch, true, true, 1) == STANDBY_NONE);
    }

    REQUIRE(feed(watch, false, true, 100) == STANDBY_ENTER);
    for (int i = 0; i < 5; i++) {
        REQUIRE(feed(watch, true, true, few) == STANDBY_NONE);
        REQUIRE(feed(watch, false, true, 1) == STANDBY_NONE);
    }
    REQUIRE(watch.active);
}

TEST_CASE("Standby ends by time or by its setting", "[standby]")
{
    struct standbyWatch watch = {};
    const long long start = 5000;
    REQUIRE(feed(watch, false, true, 100, start) == STANDBY_ENTER);

    SECTION("time")
    {
        const long long end = start + LIMIT;
        REQUIRE(standby_update(&watch, false, true, end - 1, LIMIT)
                == STANDBY_NONE);
        REQUIRE(standby_update(&watch, false, true, end, LIMIT)
                == STANDBY_POWER_OFF);
    }
    SECTION("setting turned off")
    {
        REQUIRE(standby_update(&watch, false, false, start, LIMIT)
                == STANDBY_POWER_OFF);
    }
}

TEST_CASE("Standby time choices", "[standby]")
{
    REQUIRE(standby_limitMs(STANDBY_4H) == 4 * 3600000LL);
    REQUIRE(standby_limitMs(STANDBY_1H) == 3600000LL);
    REQUIRE(standby_limitMs(STANDBY_12H) == 12 * 3600000LL);
    REQUIRE(standby_limitMs(STANDBY_24H) == 24 * 3600000LL);
    REQUIRE(standby_limitMs(STANDBY_TIME_NUM) == 3600000LL);
}

TEST_CASE("The radio goes dark after its last use", "[standby]")
{
    struct darkWatch watch = {};

    REQUIRE_FALSE(standby_dark(&watch, true, true, 1000));
    REQUIRE_FALSE(standby_dark(&watch, true, false, 1000 + DARK_IDLE_MS - 1));
    REQUIRE(standby_dark(&watch, true, false, 1000 + DARK_IDLE_MS));
    REQUIRE(standby_dark(&watch, true, false, 900000));
    REQUIRE_FALSE(standby_dark(&watch, true, true, 900001));
    REQUIRE_FALSE(standby_dark(&watch, true, false, 900002));
}

TEST_CASE("Without the setting the radio does not go dark", "[standby]")
{
    struct darkWatch watch = {};

    REQUIRE_FALSE(standby_dark(&watch, false, false, 5 * DARK_IDLE_MS));
    // Chosen now: the time starts now
    REQUIRE_FALSE(standby_dark(&watch, true, false, 5 * DARK_IDLE_MS + 1));
}

TEST_CASE("A notice comes once before the time limit", "[standby]")
{
    static constexpr long long HOUR = 3600000;
    struct standbyWatch watch = {};

    auto at = [&](const long long now) {
        return standby_update(&watch, false, true, now, HOUR);
    };

    for (int i = 1; i < STANDBY_READINGS; i++)
        REQUIRE(at(1000) == STANDBY_NONE);
    REQUIRE(at(1000) == STANDBY_ENTER);
    REQUIRE(at(999 + HOUR - STANDBY_NOTICE_MS) == STANDBY_NONE);
    REQUIRE(at(1000 + HOUR - STANDBY_NOTICE_MS) == STANDBY_NOTICE);
    REQUIRE(at(1001 + HOUR - STANDBY_NOTICE_MS) == STANDBY_NONE);
    REQUIRE(at(1000 + HOUR) == STANDBY_POWER_OFF);
}

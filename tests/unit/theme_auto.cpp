/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/theme_auto.h"

static constexpr uint32_t HOUR = 3600;
static constexpr uint32_t DAY = 24 * HOUR;
// 2026-06-21 00:00 UTC
static constexpr uint32_t MIDSUMMER = 9668 * DAY;

TEST_CASE("Night by the clock", "[theme]")
{
    static const struct position nowhere = {};
    settings_t s = default_settings;

    REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY));

    s.nightMode = NIGHT_CLOCK;
    s.nightFrom = 21;
    s.nightTo = 6;
    s.utc_timezone = 0;
    REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, 0));
    REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY + (21 * HOUR) - 1));
    REQUIRE(themeAuto_isNight(&s, &nowhere, DAY + (21 * HOUR)));
    REQUIRE(themeAuto_isNight(&s, &nowhere, DAY + (6 * HOUR) - 1));
    REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY + (6 * HOUR)));

    SECTION("in local time")
    {
        s.utc_timezone = 4; // UTC+2
        REQUIRE(themeAuto_isNight(&s, &nowhere, DAY + (19 * HOUR)));
        s.utc_timezone = -4;
        REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY + (22 * HOUR)));
        REQUIRE(themeAuto_isNight(&s, &nowhere, DAY + (23 * HOUR)));
    }

    SECTION("not over midnight")
    {
        s.nightFrom = 1;
        s.nightTo = 5;
        REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY));
        REQUIRE(themeAuto_isNight(&s, &nowhere, DAY + HOUR));
        REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY + (5 * HOUR)));
    }

    SECTION("the same hour is never")
    {
        s.nightTo = 21;
        for (uint32_t hour = 0; hour < 24; hour++)
            REQUIRE_FALSE(themeAuto_isNight(&s, &nowhere, DAY + (hour * HOUR)));
    }
}

TEST_CASE("Night by the sun", "[theme]")
{
    struct position pos = { 50000000, 15000000, 0, POSITION_FIXED };
    settings_t s = default_settings;

    s.nightMode = NIGHT_SUN;
    s.nightFrom = 21;
    s.nightTo = 6;
    s.utc_timezone = 0;

    // Sunrise 02:51, sunset 19:12 UTC, each within a few minutes
    REQUIRE(themeAuto_isNight(&s, &pos, MIDSUMMER + (2 * HOUR)));
    REQUIRE_FALSE(themeAuto_isNight(&s, &pos, MIDSUMMER + (4 * HOUR)));
    REQUIRE_FALSE(themeAuto_isNight(&s, &pos, MIDSUMMER + (18 * HOUR)));
    REQUIRE(themeAuto_isNight(&s, &pos, MIDSUMMER + (20 * HOUR)));

    SECTION("in the far north it is day all summer")
    {
        pos.latitude = 75000000;
        for (uint32_t hour = 0; hour < 24; hour++)
            REQUIRE_FALSE(
                themeAuto_isNight(&s, &pos, MIDSUMMER + (hour * HOUR)));
    }

    SECTION("and night all winter")
    {
        pos.latitude = 75000000;
        REQUIRE(
            themeAuto_isNight(&s, &pos, MIDSUMMER + (183 * DAY) + (12 * HOUR)));
    }

    SECTION("without a position the hours count")
    {
        pos.source = POSITION_NONE;
        REQUIRE_FALSE(themeAuto_isNight(&s, &pos, MIDSUMMER + (20 * HOUR)));
        REQUIRE(themeAuto_isNight(&s, &pos, MIDSUMMER + (21 * HOUR)));
    }
}

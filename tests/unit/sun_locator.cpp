/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "core/locator.h"
#include "core/sun.h"

static constexpr float DEG = 57.2957795f;

static std::string locatorOf(const int32_t lat, const int32_t lon)
{
    char text[LOCATOR_SIZE];
    locator_print(text, lat, lon);
    return text;
}

TEST_CASE("Locators of known places", "[locator]")
{
    // The Munich example of the common description of the system, and the ARRL
    REQUIRE(locatorOf(48146660, 11608330) == "JN58TD25");
    REQUIRE(locatorOf(41714775, -72727260).substr(0, 6) == "FN31PR");
    REQUIRE(locatorOf(-34910000, -56211660).substr(0, 6) == "GF15VC");
    REQUIRE(locatorOf(0, 0) == "JJ00AA00");
    REQUIRE(locatorOf(-1, -1) == "II99XX99");
    REQUIRE(locatorOf(-90000000, -180000000) == "AA00AA00");
    REQUIRE(locatorOf(90000000, 180000000) == "RR99XX99");
}

TEST_CASE("The middle of a locator", "[locator]")
{
    int32_t lat = 0;
    int32_t lon = 0;

    REQUIRE(locator_parse("JN58", &lat, &lon) == 0);
    REQUIRE(lat == 48500000);
    REQUIRE(lon == 11000000);
    REQUIRE(locator_parse("jn58td", &lat, &lon) == 0);
    REQUIRE(lat == 48145833);
    REQUIRE(lon == 11625000);
    REQUIRE(locator_parse("GF15VC31", &lat, &lon) == 0);
    REQUIRE(locatorOf(lat, lon) == "GF15VC31");

    for (const char *bad : { "", "JN", "JN5", "JN58T", "SN58", "JNA8", "JN58YD",
                             "JN58TD2", "JN58TD25AA" })
        REQUIRE(locator_parse(bad, &lat, &lon) == -EINVAL);
}

TEST_CASE("Position of the sun", "[sun]")
{
    // Meeus, Astronomical Algorithms, examples 25.a and 28.a. The method is
    // good for 0.01 degrees
    float declination = 0;
    float equation = 0;

    sun_position(-2636.5, &declination, &equation);
    REQUIRE(std::fabs((declination * DEG) + 7.78507f) < 0.001f);
    REQUIRE(std::fabs((equation * DEG) - 3.427351f) < 0.01f);
}

TEST_CASE("Sunrise and sunset", "[sun]")
{
    // From the Python package ephem, without its refraction
    static const struct {
        const char *name;
        int32_t lat;
        int32_t lon;
        uint32_t day;
        uint32_t noon;
        uint8_t state;
        uint32_t rise;
        uint32_t set;
        uint8_t twilight;
        uint32_t dawn;
        uint32_t dusk;
    } CASES[] = {
        { "Prague, summer", 50080000, 14420000, 835358400, 835355048, SUN_RISES,
          835325554, 835384541, SUN_RISES, 835322865, 835387230 },
        { "Prague, winter", 50080000, 14420000, 852033600, 852030316, SUN_RISES,
          852015674, 852044968, SUN_RISES, 852013373, 852047270 },
        { "Sydney", -33870000, 151210000, 857174400, 857182055, SUN_RISES,
          857158944, 857205132, SUN_RISES, 857157417, 857206655 },
        { "Quito", -180000, -78470000, 969728400, 969728769, SUN_RISES,
          969706974, 969750563, SUN_RISES, 969705735, 969751803 },
        { "Tromso, summer", 69650000, 18960000, 835358400, 835353958,
          SUN_STAYS_UP, 0, 0, SUN_STAYS_UP, 0, 0 },
        { "Tromso, winter", 69650000, 18960000, 851169600, 851164932,
          SUN_STAYS_DOWN, 0, 0, SUN_RISES, 851157075, 851172788 },
        { "Fiji", -17700000, 178000000, 888710400, 888711629, SUN_RISES,
          888689208, 888734035, SUN_RISES, 888687888, 888735353 },
        { "Oslo", 59910000, 10750000, 1430913600, 1430910821, SUN_RISES,
          1430881439, 1430940307, SUN_RISES, 1430878111, 1430943677 },
    };
    static constexpr int64_t TOLERANCE_S = 60;
    const auto near = [](uint32_t a, uint32_t b) {
        return std::llabs((int64_t)a - (int64_t)b) <= TOLERANCE_S;
    };

    for (const auto &c : CASES) {
        struct sunDay day;

        INFO(c.name);
        sun_day(c.day, c.lat, c.lon, SUN_HORIZON, &day);
        REQUIRE(near(day.noon, c.noon));
        REQUIRE(day.state == c.state);
        if (c.state == SUN_RISES) {
            REQUIRE(near(day.rise, c.rise));
            REQUIRE(near(day.set, c.set));
        }

        sun_day(c.day, c.lat, c.lon, SUN_TWILIGHT, &day);
        REQUIRE(day.state == c.twilight);
        if (c.twilight == SUN_RISES) {
            REQUIRE(near(day.rise, c.dawn));
            REQUIRE(near(day.set, c.dusk));
        }
    }
}

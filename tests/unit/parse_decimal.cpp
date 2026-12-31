/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "core/utils.h"

/*
 * The same bits and the same end as strtod().
 */
static bool sameAsStrtod(const char *text)
{
    char *wantEnd;
    const char *gotEnd;
    const double want = strtod(text, &wantEnd);
    const double got = utils_parseDecimal(text, &gotEnd);

    return (memcmp(&want, &got, sizeof(want)) == 0) && (wantEnd == gotEnd);
}

TEST_CASE("Decimal numbers as strtod() reads them", "[utils][decimal]")
{
    static const char *const texts[] = {
        "0",       "-0",       "+0.0",    "1",          "  12.5",
        ".5",      "5.",       "-.5e1",   "1e22",       "1e-22",
        "1e",      "1e+",      "1ex",     "2 ",         "12 34",
        "1.2.3",   "",         " ",       "-",          ".",
        "+.",      "e5",       "abc",     "0000000000000000001",
        "+.66816e-4", "+.00000e-0", "24123.12345678",   "15.50123456",
        "51.6416", "00000012345678901234e-5", "+.     e-0",
    };

    for (const char *text : texts) {
        CAPTURE(text);
        REQUIRE(sameAsStrtod(text));
    }
}

TEST_CASE("Numbers of two line elements as strtod()", "[utils][decimal]")
{
    std::mt19937_64 random(1);
    char text[32];

    // Every field of a TLE: up to 15 digits, a point anywhere in them
    for (int i = 0; i < 1000000; i++) {
        const int fraction = (int)(random() % 13);
        const uint64_t whole = random() % 1000;
        uint64_t limit = 1;
        for (int d = 0; d < fraction; d++)
            limit *= 10;
        snprintf(text, sizeof(text), "%s%" PRIu64 ".%0*" PRIu64,
                 (random() & 1) ? "-" : " ", whole, fraction,
                 (fraction > 0) ? (random() % limit) : 0);
        if (!sameAsStrtod(text))
            FAIL(text);
    }

    // The drag term: five digits after the point and a power of ten
    for (uint32_t digits = 0; digits < 100000; digits++) {
        for (int power = -9; power <= 9; power++) {
            snprintf(text, sizeof(text), "+.%05" PRIu32 "e%+d", digits, power);
            if (!sameAsStrtod(text))
                FAIL(text);
        }
    }
}

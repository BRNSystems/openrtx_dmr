/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/converter.h"
#include "core/state.h"

static settings_t withOffset(const char *text)
{
    settings_t s = default_settings;
    REQUIRE(converter_parse(text, &s.converterOffset) == 0);
    s.converterOn = 1;
    return s;
}

static bool shows(const settings_t &s, const freq_t tuned, const char *text)
{
    char buf[CONVERTER_TEXT_SIZE];
    converter_label(buf, sizeof(buf), &s, tuned);
    return strcmp(buf, text) == 0;
}

TEST_CASE("A converter is off by default and changes nothing", "[converter]")
{
    const settings_t s = default_settings;

    REQUIRE_FALSE(converter_active(&s));
    REQUIRE_FALSE(converter_txBlocked(&s));
    REQUIRE(converter_shown(&s, 433500000) == 433500000);
    REQUIRE(converter_tuned(&s, 433500000) == 433500000);
    REQUIRE(shows(s, 145012500, "145.01250"));
}

TEST_CASE("Frequencies are shown at the antenna", "[converter]")
{
    SECTION("Short waves through an up converter")
    {
        const settings_t s = withOffset("-125");
        REQUIRE(converter_shown(&s, 139200000) == 14200000);
        REQUIRE(shows(s, 139200000, "C14.20000"));
        REQUIRE(converter_tuned(&s, 14200000) == 139200000);
    }

    SECTION("A satellite through a down converter, above 32 bits of Hz")
    {
        const settings_t s = withOffset("10057.0125");
        REQUIRE(converter_shown(&s, 432537500) == 10489550000LL);
        REQUIRE(shows(s, 432537500, "C10489.55000"));
        // The keypad has no digits for the thousands
        REQUIRE(converter_tuned(&s, 489550000) == 432537500);
    }

    SECTION("Below zero")
    {
        const settings_t s = withOffset("-200");
        REQUIRE(shows(s, 145500000, "C-54.50000"));
    }

    SECTION("The longest text fits")
    {
        const settings_t s = withOffset("-100000");
        REQUIRE(shows(s, 0, "C-100000.00000"));
    }
}

TEST_CASE("Transmitting into a converter is refused", "[converter]")
{
    settings_t s = withOffset("-125");
    REQUIRE(converter_txBlocked(&s));

    state.settings = s;
    REQUIRE_FALSE(state_txAllowed());

    SECTION("Unless allowed")
    {
        s.converterTx = 1;
        REQUIRE_FALSE(converter_txBlocked(&s));
        state.settings = s;
        REQUIRE(state_txAllowed());

        // Never against another inhibit
        state.txDisable = true;
        REQUIRE_FALSE(state_txAllowed());
        state.txDisable = false;
    }

    SECTION("Not while it is off")
    {
        s.converterOn = 0;
        REQUIRE_FALSE(converter_active(&s));
        REQUIRE_FALSE(converter_txBlocked(&s));
    }

    SECTION("Nor without an offset")
    {
        s.converterOffset = 0;
        REQUIRE_FALSE(converter_txBlocked(&s));
    }
}

TEST_CASE("Offsets typed", "[converter]")
{
    int32_t offset = 7;

    REQUIRE(converter_parse("116", &offset) == 0);
    REQUIRE(offset == 1160000);
    REQUIRE(converter_parse("-0.0001", &offset) == 0);
    REQUIRE(offset == -1);
    REQUIRE(converter_parse("28.", &offset) == 0);
    REQUIRE(offset == 280000);
    REQUIRE(converter_parse("100000.0000", &offset) == 0);
    REQUIRE(offset == CONVERTER_OFFSET_MAX);

    REQUIRE(converter_parse("100000.0001", &offset) == -ERANGE);
    REQUIRE(converter_parse("99999999999", &offset) == -ERANGE);
    for (const char *bad : { "", "-", ".", "1.2.3", "1.00001", "12a", "--1" })
        REQUIRE(converter_parse(bad, &offset) == -EINVAL);
    REQUIRE(offset == CONVERTER_OFFSET_MAX);
}

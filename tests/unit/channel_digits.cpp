/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/channel_digits.h"

TEST_CASE("A channel number is typed digit by digit", "[channel][digits]")
{
    struct channelDigits digits = {};

    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_1S, 100000));

    channelDigits_type(&digits, 1, 1000);
    channelDigits_type(&digits, 2, 1500);
    REQUIRE(digits.number == 12);
    REQUIRE(digits.count == 2);

    // Counted from the last digit
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_1S, 2499));
    REQUIRE(channelDigits_due(&digits, CHANNEL_DIGITS_1S, 2500));
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_2S, 3499));
    REQUIRE(channelDigits_due(&digits, CHANNEL_DIGITS_2S, 3500));
    REQUIRE(channelDigits_due(&digits, CHANNEL_DIGITS_4S, 5500));
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_ENTER, 99999));
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_OFF, 99999));
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_NUM, 99999));
}

TEST_CASE("Digits of a channel number taken back", "[channel][digits]")
{
    struct channelDigits digits = {};

    channelDigits_type(&digits, 0, 0);
    channelDigits_type(&digits, 7, 0);
    REQUIRE(digits.number == 7);
    REQUIRE(digits.count == 2);

    channelDigits_delete(&digits, 900);
    REQUIRE(digits.count == 1);
    REQUIRE_FALSE(channelDigits_due(&digits, CHANNEL_DIGITS_1S, 1000));
    channelDigits_delete(&digits, 900);
    channelDigits_delete(&digits, 900);
    REQUIRE(digits.count == 0);
    REQUIRE(digits.number == 0);
}

TEST_CASE("A fifth digit starts a new channel number", "[channel][digits]")
{
    struct channelDigits digits = {};

    for (int i = 0; i < CHANNEL_DIGITS_MAX; i++)
        channelDigits_type(&digits, 9, 0);
    REQUIRE(digits.number == 9999);
    channelDigits_type(&digits, 3, 0);
    REQUIRE(digits.number == 3);
    REQUIRE(digits.count == 1);
}

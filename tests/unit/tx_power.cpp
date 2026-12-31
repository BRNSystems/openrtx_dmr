/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cstring>

#include <catch2/catch_test_macros.hpp>

#include "core/freq_trim.h"
#include "core/tx_power.h"

TEST_CASE("TX power levels expose the GDCKO low-power steps", "[txpower]")
{
    REQUIRE(tx_power_level_mw(TX_POWER_50_MW) == 50U);
    REQUIRE(tx_power_level_mw(TX_POWER_250_MW) == 250U);
    REQUIRE(tx_power_level_mw(TX_POWER_500_MW) == 500U);
    REQUIRE(tx_power_level_mw(TX_POWER_750_MW) == 750U);
    REQUIRE(tx_power_level_mw(TX_POWER_1_W) == 1000U);
    REQUIRE(tx_power_level_mw(TX_POWER_2_W) == 2000U);
    REQUIRE(tx_power_level_mw(TX_POWER_3_W) == 3000U);
    REQUIRE(tx_power_level_mw(TX_POWER_CUSTOM) == 0U);
}

TEST_CASE("TX power custom entry has a stable label", "[txpower]")
{
    REQUIRE(std::strcmp(tx_power_level_label(TX_POWER_CUSTOM), "+W-") == 0);
    REQUIRE(std::strcmp(tx_power_level_label(TX_POWER_LEVEL_COUNT), "1W") == 0);
}
TEST_CASE("TX power levels below 50 mW", "[txpower]")
{
    REQUIRE(tx_power_level_mw(TX_POWER_25_MW) == 25U);
    REQUIRE(tx_power_level_mw(TX_POWER_1_MW) == 1U);
    // Min caps the channel power like the others
    REQUIRE(tx_power_level_mw(TX_POWER_MIN) != 0U);
    REQUIRE(std::strcmp(tx_power_level_label(TX_POWER_MIN), "Min") == 0);
    REQUIRE(tx_power_low_fraction(TX_POWER_MIN) == 0U);
    REQUIRE(tx_power_low_fraction(TX_POWER_50_MW) == 0U);
    REQUIRE(tx_power_low_fraction(TX_POWER_1_MW)
            < tx_power_low_fraction(TX_POWER_5_MW));
    REQUIRE(tx_power_low_fraction(TX_POWER_10_MW)
            < tx_power_low_fraction(TX_POWER_25_MW));
}

TEST_CASE("TX power levels step lowest first", "[txpower]")
{
    uint8_t level = TX_POWER_MIN;
    uint32_t last = 0;

    // Up through every level once, the power rising, Custom APC last
    for (uint8_t i = 0; i < TX_POWER_LEVEL_COUNT - 1; i++) {
        REQUIRE(tx_power_level_mw(level) >= last);
        last = tx_power_level_mw(level);
        level = tx_power_level_next(level, true, true);
    }
    REQUIRE(level == TX_POWER_CUSTOM);
    REQUIRE(tx_power_level_next(level, true, true) == TX_POWER_MIN);
    REQUIRE(tx_power_level_next(TX_POWER_MIN, false, true) == TX_POWER_CUSTOM);

    // Without Custom APC the highest wraps to Min
    REQUIRE(tx_power_level_next(TX_POWER_LEVEL_8, true, false) == TX_POWER_MIN);
    REQUIRE(tx_power_level_next(TX_POWER_MIN, false, false)
            == TX_POWER_LEVEL_8);
    REQUIRE(tx_power_level_next(TX_POWER_50_MW, false, false)
            == TX_POWER_25_MW);
}

TEST_CASE("Frequency trim follows the frequency", "[freqtrim]")
{
    REQUIRE(freqTrim_apply(433500000, 0) == 433500000);
    REQUIRE(freqTrim_apply(433500000, 20) == 433500867);
    REQUIRE(freqTrim_apply(433500000, -20) == 433499133);
    REQUIRE(freqTrim_apply(145000000, 100) == 145001450);
    REQUIRE(freqTrim_apply(480000000, -FREQ_TRIM_MAX) == 479995200);
}

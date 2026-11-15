/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cstring>

#include <catch2/catch_test_macros.hpp>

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
/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/safe_start.h"
#include "rtx/rtx.h"

static settings_t holding(const uint8_t mode)
{
    settings_t s = default_settings;

    s.safeStart = mode;
    s.safeStartTime = SAFE_START_30S;
    s.safeStartVolume = SAFE_START_25;
    return s;
}

TEST_CASE("Nothing is held as delivered", "[safestart]")
{
    struct safeStartHold hold = {};

    REQUIRE(safeStart_left(&hold, &default_settings, 0, false) == 0);
    REQUIRE(hold.over);
}

TEST_CASE("The hold after power-on ends once", "[safestart]")
{
    const settings_t s = holding(SAFE_START_BOTH);
    struct safeStartHold hold = {};

    REQUIRE(safeStart_left(&hold, &s, 0, false) == 30);
    REQUIRE(safeStart_left(&hold, &s, 1, false) == 30);
    REQUIRE(safeStart_left(&hold, &s, 29001, false) == 1);

    SECTION("with the time")
    {
        REQUIRE(safeStart_left(&hold, &s, 30000, false) == 0);
    }

    SECTION("with the PTT")
    {
        REQUIRE(safeStart_left(&hold, &s, 29002, true) == 0);
    }

    // The tick wraps after 49 days
    REQUIRE(safeStart_left(&hold, &s, 5, false) == 0);
}

TEST_CASE("The time counts from power-on", "[safestart]")
{
    const settings_t s = holding(SAFE_START_BOTH);
    struct safeStartHold hold = {};

    // Over the wrap of the tick
    hold.since = UINT32_MAX - 999;
    REQUIRE(safeStart_left(&hold, &s, UINT32_MAX - 999, false) == 30);
    REQUIRE(safeStart_left(&hold, &s, 28000, false) == 1);
    REQUIRE(safeStart_left(&hold, &s, 29000, false) == 0);
}

TEST_CASE("What is held is a setting", "[safestart]")
{
    settings_t s = holding(SAFE_START_NO_TX);

    REQUIRE(safeStart_holdsTx(&s, 1));
    REQUIRE_FALSE(safeStart_holdsTx(&s, 0));
    REQUIRE(safeStart_volume(&s, 1, 255) == 255);

    s.safeStart = SAFE_START_QUIET;
    REQUIRE_FALSE(safeStart_holdsTx(&s, 1));
    REQUIRE(safeStart_volume(&s, 1, 255) == 64);
    REQUIRE(safeStart_volume(&s, 1, 12) == 12);
    REQUIRE(safeStart_volume(&s, 0, 255) == 255);

    s.safeStart = SAFE_START_BOTH;
    REQUIRE(safeStart_holdsTx(&s, 1));
    REQUIRE(safeStart_volume(&s, 1, 255) == 64);
}

TEST_CASE("While held only the PTT transmits", "[safestart]")
{
    rtxStatus_t status = {};

    REQUIRE_FALSE(rtx_ownTxDisabled(&status, false));
    status.txHeld = 1;
    REQUIRE_FALSE(rtx_txDisabled(&status));
    REQUIRE(rtx_voxDisabled(&status));
    REQUIRE(rtx_replyDisabled(&status, true));
    REQUIRE(rtx_ownTxDisabled(&status, true));
    REQUIRE(rtx_txDisabledForFileSend(&status, true));

    // It lifts nothing
    status.txDisable = 1;
    REQUIRE(rtx_txDisabled(&status));
}

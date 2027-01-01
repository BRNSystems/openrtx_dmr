/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

extern "C" {
#include "core/auto_tx.h"
#include "core/state.h"
}

static constexpr uint32_t MINUTE_MS = 60000;
static constexpr uint32_t HOUR_MS = 60 * MINUTE_MS;

/*
 * How many of the calls, one each step, are let through.
 */
static int takeMany(uint32_t &now, const int calls, const uint32_t stepMs)
{
    int taken = 0;

    for (int i = 0; i < calls; i++) {
        taken += autoTx_take(now) ? 1 : 0;
        now += stepMs;
    }

    return taken;
}

TEST_CASE("No minute holds more than the limit", "[autotx]")
{
    static uint32_t now = 10 * HOUR_MS;
    now += 3 * HOUR_MS;
    state.settings.autoTxMinute = AUTO_TX_MINUTE_5;
    state.settings.autoTxHour = AUTO_TX_HOUR_ANY;

    SECTION("a burst")
    {
        CHECK(takeMany(now, 20, 10) == 5);
        CHECK_FALSE(autoTx_left(now));
        now += MINUTE_MS - 1000;
        CHECK_FALSE(autoTx_left(now));
        now += 7000;
        CHECK(autoTx_left(now));
        CHECK(takeMany(now, 20, 10) == 5);
    }
    SECTION("any sixty seconds of steady asking")
    {
        uint32_t sent[200];
        int count = 0;
        for (int i = 0; i < 600; i++) {
            if (autoTx_take(now) && (count < 200))
                sent[count++] = now;
            now += 1000;
        }
        // Six more seconds of rounding at most
        CHECK(count >= 40);
        for (int i = 5; i < count; i++)
            CHECK((sent[i] - sent[i - 5]) >= MINUTE_MS);
    }
}

TEST_CASE("The hour has a limit of its own", "[autotx]")
{
    static uint32_t now = 100 * HOUR_MS;
    now += 3 * HOUR_MS;
    state.settings.autoTxHour = AUTO_TX_HOUR_30;

    SECTION("with none for the minute")
    {
        state.settings.autoTxMinute = AUTO_TX_MINUTE_ANY;
        CHECK(takeMany(now, 100, 1000) == 30);
        now += HOUR_MS + 5 * MINUTE_MS;
        CHECK(takeMany(now, 100, 1000) == 30);
    }
    SECTION("the smaller one decides")
    {
        state.settings.autoTxMinute = AUTO_TX_MINUTE_10;
        CHECK(takeMany(now, 60, 1000) == 10);
        CHECK(takeMany(now, 600, 1000) == 20);
    }
    SECTION("both off: everything")
    {
        state.settings.autoTxMinute = AUTO_TX_MINUTE_ANY;
        state.settings.autoTxHour = AUTO_TX_HOUR_ANY;
        CHECK(takeMany(now, 1000, 10) == 1000);
    }
    SECTION("what was not limited counts for a limit set later")
    {
        state.settings.autoTxMinute = AUTO_TX_MINUTE_ANY;
        state.settings.autoTxHour = AUTO_TX_HOUR_ANY;
        CHECK(takeMany(now, 1000, 10) == 1000);
        state.settings.autoTxHour = AUTO_TX_HOUR_120;
        CHECK_FALSE(autoTx_left(now));
    }
}

TEST_CASE("The limit holds after a long silence and a turn of the clock",
          "[autotx]")
{
    state.settings.autoTxMinute = AUTO_TX_MINUTE_2;
    state.settings.autoTxHour = AUTO_TX_HOUR_ANY;

    uint32_t now = UINT32_MAX - 1000;
    CHECK(takeMany(now, 5, 100) == 2);
    now = 5000;
    CHECK(takeMany(now, 5, 100) == 2);
    now += 40 * HOUR_MS;
    CHECK(takeMany(now, 5, 100) == 2);
}

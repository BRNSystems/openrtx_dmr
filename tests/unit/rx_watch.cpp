/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/rx_watch.h"
#include "core/settings.h"

static constexpr uint32_t SLEEP = 200;

/*
 * Run a quiet watch from one tick to another in steps of 10 ms.
 *
 * @return the ticks awake or looking, ms.
 */
static uint32_t runQuiet(struct rxWatch &watch, const uint32_t from,
                         const uint32_t length)
{
    uint32_t awake = 0;

    for (uint32_t t = 0; t < length; t += 10) {
        if (rxWatch_update(&watch, false, SLEEP, from + t) != RX_WATCH_ASLEEP)
            awake += 10;
    }

    return awake;
}

TEST_CASE("A quiet channel puts the receiver to sleep", "[rxwatch]")
{
    // Also over the wrap of the tick
    for (const uint32_t start : { 1000U, UINT32_MAX - 2000U }) {
        struct rxWatch watch = {};
        rxWatch_wake(&watch, start);

        REQUIRE(runQuiet(watch, start, RX_WATCH_HOLD_MS) == RX_WATCH_HOLD_MS);
        const uint32_t awake =
            runQuiet(watch, start + RX_WATCH_HOLD_MS, 10 * (SLEEP + 90));
        REQUIRE(awake == 10 * RX_WATCH_LOOK_MS);
    }
}

TEST_CASE("A signal in a look keeps the receiver on", "[rxwatch]")
{
    struct rxWatch watch = {};
    runQuiet(watch, 0, RX_WATCH_HOLD_MS + 10);
    REQUIRE(watch.state == RX_WATCH_ASLEEP);

    uint32_t now = RX_WATCH_HOLD_MS + SLEEP + 10;
    REQUIRE(rxWatch_update(&watch, false, SLEEP, now) == RX_WATCH_LOOKING);
    REQUIRE(rxWatch_settling(&watch, now + RX_WATCH_SETTLE_MS - 1));
    REQUIRE_FALSE(rxWatch_settling(&watch, now + RX_WATCH_SETTLE_MS));

    now += RX_WATCH_SETTLE_MS;
    REQUIRE(rxWatch_update(&watch, true, SLEEP, now) == RX_WATCH_AWAKE);
    REQUIRE_FALSE(rxWatch_settling(&watch, now));
    // It stays on for the whole hold time after the signal
    REQUIRE(runQuiet(watch, now, RX_WATCH_HOLD_MS) == RX_WATCH_HOLD_MS);
    REQUIRE(rxWatch_update(&watch, false, SLEEP, now + RX_WATCH_HOLD_MS)
            == RX_WATCH_ASLEEP);
}

TEST_CASE("A transmission or a new frequency wakes at once", "[rxwatch]")
{
    struct rxWatch watch = {};
    runQuiet(watch, 0, RX_WATCH_HOLD_MS + 10);

    SECTION("busy")
    {
        REQUIRE(rxWatch_update(&watch, true, SLEEP, RX_WATCH_HOLD_MS + 20)
                == RX_WATCH_AWAKE);
    }
    SECTION("wake")
    {
        rxWatch_wake(&watch, RX_WATCH_HOLD_MS + 20);
        REQUIRE(watch.state == RX_WATCH_AWAKE);
    }
}

TEST_CASE("Sleep time choices", "[rxwatch]")
{
    REQUIRE(rxWatch_sleepMs(RX_SAVE_200MS) == 200);
    REQUIRE(rxWatch_sleepMs(RX_SAVE_2S) == 2000);
    REQUIRE(rxWatch_sleepMs(RX_SAVE_SLEEP_NUM) == 200);
}

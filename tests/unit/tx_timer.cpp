/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/settings.h"
#include "core/tx_timer.h"

static constexpr uint32_t SHORT_MS = PTT_LATCH_SHORT_MS / 2;
static constexpr uint32_t LONG_MS = PTT_LATCH_SHORT_MS * 2;

TEST_CASE("TX timer choices and pre-alert", "[tx_timer]")
{
    SECTION("Choices")
    {
        REQUIRE(txTimer_limitS(0) == 0);
        REQUIRE(txTimer_limitS(5) == 300);
        REQUIRE(txTimer_limitS(TX_TIMER_CHOICES) == 0);
        REQUIRE(txTimer_alertS(TOT_ALERT_OFF) == 0);
        REQUIRE(txTimer_alertS(TOT_ALERT_10S) == 10);
        REQUIRE(txTimer_alertS(TOT_ALERT_30S) == 30);
        REQUIRE(txTimer_alertS(TOT_ALERTS) == 0);
    }

    SECTION("Alert once, at the crossing")
    {
        REQUIRE_FALSE(txTimer_alertDue(60, 10, 49000, 49990));
        REQUIRE(txTimer_alertDue(60, 10, 49990, 50020));
        REQUIRE_FALSE(txTimer_alertDue(60, 10, 50020, 50050));
    }

    SECTION("No alert without a timer or with a lead too long")
    {
        REQUIRE_FALSE(txTimer_alertDue(0, 10, 0, 100000));
        REQUIRE_FALSE(txTimer_alertDue(30, 30, 0, 100000));
        REQUIRE_FALSE(txTimer_alertDue(60, 0, 0, 100000));
    }

    SECTION("End of TX")
    {
        REQUIRE(txTimer_endMs(60, false, false) == 0);
        REQUIRE(txTimer_endMs(60, true, false) == 60000);
        REQUIRE(txTimer_endMs(0, true, false) == 0);
        REQUIRE(txTimer_endMs(60, false, true) == 60000);
        REQUIRE(txTimer_endMs(0, false, true) == TX_LATCH_MAX_S * 1000U);
    }
}

TEST_CASE("PTT toggle latch", "[tx_timer][ptt]")
{
    struct pttLatch l;
    pttLatch_reset(&l);

    SECTION("Without the toggle TX follows the PTT")
    {
        REQUIRE_FALSE(pttLatch_update(&l, false, false, 0));
        REQUIRE(pttLatch_update(&l, true, false, 10));
        REQUIRE_FALSE(pttLatch_update(&l, false, false, 10 + SHORT_MS));
        REQUIRE_FALSE(pttLatch_update(&l, false, false, 2000));
    }

    SECTION("A short press latches, the next press ends it")
    {
        REQUIRE(pttLatch_update(&l, true, true, 10));
        REQUIRE(pttLatch_update(&l, false, true, 10 + SHORT_MS));
        REQUIRE(pttLatch_update(&l, false, true, 5000));
        REQUIRE_FALSE(pttLatch_update(&l, true, true, 6000));
        REQUIRE_FALSE(pttLatch_update(&l, true, true, 6000 + LONG_MS));
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 8000));
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 9000));
    }

    SECTION("A long press transmits while held")
    {
        REQUIRE(pttLatch_update(&l, true, true, 10));
        REQUIRE(pttLatch_update(&l, true, true, 10 + LONG_MS));
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 20 + LONG_MS));
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 5000));
    }

    SECTION("Cancelled while held: nothing until released")
    {
        REQUIRE(pttLatch_update(&l, true, true, 10));
        pttLatch_cancel(&l);
        REQUIRE_FALSE(pttLatch_update(&l, true, true, 20));
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 30));
        REQUIRE(pttLatch_update(&l, true, true, 1000));
    }

    SECTION("Cancelled while latched")
    {
        REQUIRE(pttLatch_update(&l, true, true, 10));
        REQUIRE(pttLatch_update(&l, false, true, 10 + SHORT_MS));
        pttLatch_cancel(&l);
        REQUIRE_FALSE(pttLatch_update(&l, false, true, 2000));
        REQUIRE(pttLatch_update(&l, true, true, 3000));
    }
}

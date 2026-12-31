/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "core/state.h"
#include "emulator.h"
#include "rtx/OpMode_M17.hpp"
#include "rtx/rtx.h"

static constexpr int STEPS = 10;

/**
 * Run the mode until it receives.
 *
 * @return true if it does, within a few steps.
 */
static bool receives(OpMode_M17 &mode, rtxStatus_t &status)
{
    for (int i = 0; i < STEPS; i++) {
        mode.update(&status, false);
        if ((status.opStatus == RX)
            && (status.smsTxRequest == SMS_TX_REQUEST_NONE))
            return true;
    }

    return false;
}

TEST_CASE("M17 receives again after a text refused with TX disabled",
          "[m17][rtx]")
{
    rtxStatus_t status;
    std::memset(&status, 0, sizeof(status));
    status.opMode = OPMODE_M17;
    std::strcpy(status.source_address, "OM1ABC");
    std::strcpy(state.m17SmsText, "hello");

    OpMode_M17 mode;
    mode.enable();
    REQUIRE(receives(mode, status));

    SECTION("disabled by the channel")
    {
        status.txDisable = 1;
    }
    SECTION("disabled by a menu")
    {
        status.uiTxDisable = 1;
    }
    SECTION("answers alone")
    {
        status.txRepliesOnly = 1;
    }

    status.smsTxRequest = SMS_TX_REQUEST_M17;
    REQUIRE(receives(mode, status));
    REQUIRE(status.smsTxGeneration == 1);
    mode.disable();
}

TEST_CASE("M17 receives again after a PTT that starts no transmission",
          "[m17][rtx]")
{
    rtxStatus_t status;
    std::memset(&status, 0, sizeof(status));
    status.opMode = OPMODE_M17;
    std::strcpy(status.source_address, "OM1ABC");

    OpMode_M17 mode;
    emulator_state.PTTstatus = false;
    mode.enable();
    REQUIRE(receives(mode, status));

    SECTION("pressed in a menu, which does not stop receiving")
    {
        status.uiTxDisable = 1;
        emulator_state.PTTstatus = true;
        for (int i = 0; i < STEPS; i++) {
            mode.update(&status, false);
            REQUIRE(status.opStatus == RX);
        }
    }
    SECTION("disabled before TX starts")
    {
        emulator_state.PTTstatus = true;
        mode.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        status.uiTxDisable = 1;
        REQUIRE(receives(mode, status));
    }
    SECTION("released before TX starts")
    {
        emulator_state.PTTstatus = true;
        mode.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        emulator_state.PTTstatus = false;
        REQUIRE(receives(mode, status));
    }

    emulator_state.PTTstatus = false;
    mode.disable();
}

TEST_CASE("A message is allowed only where the rtx would send it", "[state]")
{
    std::memset(&state, 0, sizeof(state));
    REQUIRE(state_txAllowed());

    SECTION("receive only")
    {
        state.channel.rx_only = true;
    }
    SECTION("TX disabled")
    {
        state.txDisable = true;
    }
    SECTION("in a menu")
    {
        state.uiTxDisable = true;
    }
    SECTION("standby")
    {
        state.standby = true;
        state.settings.standbyTx = STANDBY_TX_ALL;
        REQUIRE(state_txAllowed());
        state.settings.standbyTx = STANDBY_TX_REPLIES;
    }

    REQUIRE_FALSE(state_txAllowed());
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <pthread.h>

#include "core/rx_all.h"
#include "core/state.h"
#include "rtx/all_modes.h"

/*
 * all_modes.cpp between the UI's configuration and the OpModes, the way
 * rtx_task() uses it.
 */

static long long now;
static bool ptt;

extern "C" long long __wrap_getTick()
{
    return now;
}

extern "C" bool __wrap_platform_getPttStatus()
{
    return ptt;
}

static rtxStatus_t ui;     // Configuration of the UI
static rtxStatus_t status; // In use
static struct allModesHeard heard;

static void configure()
{
    const uint8_t before = status.opMode;

    status = ui;
    status.opStatus = RX;
    allModes_configure(&status, before);
}

static void run(const uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i += 40) {
        now += 40;
        if (allModes_step(&status, &heard))
            configure();
        heard.found = OPMODE_NONE;
    }
}

static void start(const uint8_t mode)
{
    now = 100000;
    ptt = false;
    heard = {};
    ui = {};
    ui.opMode = mode;
    ui.rxFrequency = 433450000;
    ui.rxToneEn = 1;
    ui.canRxEn = 1;
    ui.sqlDbm = 0; // Nothing opens it
    state.settings.voxLevel = 0;
    state.settings.dualWatch = 0;
    state.settings.rxAll = 0;
    configure();
    run(80);
    REQUIRE(status.opMode == mode);
    state.settings.rxAll = 1;
    state.settings.rxAllHold = RX_ALL_HOLD_3S;
    state.settings.rxAllFm = RX_ALL_FM_1S;
}

TEST_CASE("The radio searches and receives what it finds", "[allmodes]")
{
    start(OPMODE_FM);
    run(80);
    REQUIRE(status.opMode == OPMODE_DETECT);
    REQUIRE(status.rxAllHome == OPMODE_FM);
    REQUIRE(status.rxAllAway == 0);

    heard.found = OPMODE_M17;
    run(40);
    REQUIRE(status.opMode == OPMODE_M17);
    // Filters of the channel are not for it, and nothing is sent in it
    REQUIRE(status.canRxEn == 0);
    REQUIRE(status.rxToneEn == 0);
    REQUIRE(rtx_txDisabled(&status));
    REQUIRE(rtx_ownTxDisabled(&status, true));

    // The PTT goes back to the channel
    ptt = true;
    run(40);
    REQUIRE(status.opMode == OPMODE_FM);
    REQUIRE(status.rxToneEn == 1);
    REQUIRE_FALSE(rtx_txDisabled(&status));
    ptt = false;
    run(2800);
    REQUIRE(status.opMode == OPMODE_FM);
    run(400);
    REQUIRE(status.opMode == OPMODE_DETECT);

    state.settings.rxAll = 0;
    run(40);
    REQUIRE(status.opMode == OPMODE_FM);
    REQUIRE(status.rxAllHome == 0);
}

TEST_CASE("A message and its answer have the mode of the channel",
          "[allmodes]")
{
    start(OPMODE_M17);
    run(4000);
    REQUIRE(status.opMode == OPMODE_DETECT);

    heard.request = true;
    run(40);
    heard.request = false;
    REQUIRE(status.opMode == OPMODE_M17);
    run(29000);
    REQUIRE(status.opMode == OPMODE_M17);
    run(5000);
    REQUIRE(status.opMode == OPMODE_DETECT);
}

TEST_CASE("A command reaches the M17 mode after it is on", "[allmodes]")
{
    start(OPMODE_M17);
    run(4000);
    REQUIRE(status.opMode == OPMODE_DETECT);

    const uint8_t old = ui.m17CommandGen;
    ui.m17CommandGen++;
    configure();
    REQUIRE(status.opMode == OPMODE_M17);
    REQUIRE(status.m17CommandGen == old);
    run(40);
    REQUIRE(status.opMode == OPMODE_M17);
    REQUIRE(status.m17CommandGen == ui.m17CommandGen);
}

TEST_CASE("What needs the receiver of the channel keeps it", "[allmodes]")
{
    start(OPMODE_FM);
    state.settings.dualWatch = 1;
    run(10000);
    REQUIRE(status.opMode == OPMODE_FM);
    state.settings.dualWatch = 0;
    state.settings.voxLevel = 3;
    run(10000);
    REQUIRE(status.opMode == OPMODE_FM);
    state.settings.voxLevel = 0;
    run(10000);
    REQUIRE(status.opMode == OPMODE_DETECT);

    // Another channel of a mode without this
    ui.opMode = OPMODE_APRS;
    configure();
    run(10000);
    REQUIRE(status.opMode == OPMODE_APRS);
    REQUIRE(status.rxAllHome == 0);
}

TEST_CASE("A retune by the Doppler shift keeps the mode found", "[allmodes]")
{
    start(OPMODE_FM);
    run(4000);
    heard.found = OPMODE_M17;
    run(40);
    heard.signal = true;
    ui.rxFrequency += 100;
    configure();
    run(40);
    REQUIRE(status.opMode == OPMODE_M17);

    ui.rxFrequency += 25000;
    configure();
    REQUIRE(status.opMode == OPMODE_DETECT);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstring>

extern "C" {
#include "core/cps.h"
#include "core/state.h"
#include "core/ui.h"
#include "interfaces/nvmem.h"
#include "ui/ui_default.h"
#include "ui/ui_scan.h"
}
#include "core/config_file.h"
#include "core/fs.h"
#include "emulator.h"
#include "rtx/rtx.h"

/*
 * Who tunes the radio away for a moment, against the channel saved and the
 * others that remember one to come back to. The whole core, without threads.
 */
static constexpr freq_t HOME = 433450000;
static constexpr freq_t MEMORY = 145500000;

static pthread_mutex_t rtxMutex = PTHREAD_MUTEX_INITIALIZER;
static long long now = 1000;

extern "C" long long __wrap_getTick()
{
    return now;
}

static void start()
{
    static bool opened = false;

    if (opened == false) {
        char dir[] = "/tmp/own_channel_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);

    state_init();
    state.channel = cps_getDefaultChannel();
    state.channel.rx_frequency = HOME;
    state.channel.tx_frequency = HOME;
    state.channel.mode = OPMODE_FM;
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    state.txDisable = false;
    state.uiTxDisable = false;
    emulator_state.RSSI = -125.0f;
    rtx_init(&rtxMutex);

    // It receives, with nothing on the channel
    static rtxStatus_t config;
    config = rtx_getCurrentStatus();
    config.opMode = OPMODE_FM;
    config.rxFrequency = HOME;
    config.txFrequency = HOME;
    rtx_configure(&config);
    rtx_task();
}

static freq_t savedVfo()
{
    settings_t settings = state.settings;
    channel_t vfo = cps_getDefaultChannel();

    REQUIRE(configFile_load(&settings, &vfo, nullptr) == 0);
    return vfo.rx_frequency;
}

static void end()
{
    rtx_terminate();
}

TEST_CASE("The VFO saved at the power-off", "[state]")
{
    start();

    SECTION("on a memory channel")
    {
        state.ui_screen = MAIN_MEM;
        state.channel.rx_frequency = MEMORY;
    }
    SECTION("during a scan")
    {
        bool sync = false;
        ui_scanHostRequest(SCAN_REQUEST_START_VFO, &sync);
        REQUIRE(ui_scanRunning());
        state.channel.rx_frequency = MEMORY;
    }
    ui_terminate();
    state_terminate();
    REQUIRE(savedVfo() == HOME);
    end();
}

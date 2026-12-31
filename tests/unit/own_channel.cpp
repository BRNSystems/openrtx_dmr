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
#include "core/gateway.h"
#include "core/hostlink.h"
#include "core/state.h"
#include "core/ui.h"
#include "interfaces/nvmem.h"
#include "ui/ui_default.h"
#include "ui/ui_dual.h"
#include "ui/ui_scan.h"
}
#include "core/config_file.h"
#include "core/fs.h"
#include "core/msg_contacts.h"
#include "core/relay_tx.h"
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

/*
 * A page received goes to a contact over M17: the radio changes the mode.
 */
static void leaveHome()
{
    static const char contact[] = "Relay,m17,OM1ABC\n";
    struct fsFile *f;
    struct sms_history_entry entry;

    fs_mkdir("/msg");
    REQUIRE(fs_open(&f, MSG_CONTACTS_FILE, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, contact, strlen(contact)) == (int)strlen(contact));
    REQUIRE(fs_close(f) == 0);

    state.settings.gateway = 2;
    state.settings.gatewayChannel = 0;
    gateway_run(now);
    memset(&entry, 0, sizeof(entry));
    entry.transport = SMS_TRANSPORT_POCSAG;
    entry.source = 1234;
    strcpy(entry.text, "Hello there");
    gateway_received(&entry, now);
    for (int i = 0; (i < 200) && !gateway_isAway(); i++) {
        now += 20;
        rtx_task();
        gateway_run(now);
    }
    REQUIRE(gateway_isAway());
    REQUIRE(state.channel.mode == OPMODE_M17);
}

static void end()
{
    state.settings.gateway = 0;
    gateway_run(now);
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

TEST_CASE("The gateway is away", "[gateway]")
{
    bool sync = false;

    start();
    leaveHome();

    SECTION("when the radio is switched off")
    {
        ui_terminate();
        state_terminate();
        settings_t settings = state.settings;
        channel_t vfo = cps_getDefaultChannel();
        REQUIRE(configFile_load(&settings, &vfo, nullptr) == 0);
        REQUIRE(vfo.mode == OPMODE_FM);
    }
    SECTION("when a scan begins")
    {
        ui_scanHostRequest(SCAN_REQUEST_START_VFO, &sync);
        REQUIRE(ui_scanRunning());
        ui_scanHostRequest(SCAN_REQUEST_STOP, &sync);
        REQUIRE(state.channel.mode == OPMODE_FM);
        REQUIRE(state.channel.rx_frequency == HOME);
    }
    SECTION("when the side of the dual watch changes")
    {
        state.dualRequest = DUAL_REQUEST_B;
        ui_dualUpdate(false, &sync);
        REQUIRE(state.dualSideB == 1);
        state.dualRequest = DUAL_REQUEST_A;
        ui_dualUpdate(false, &sync);
        REQUIRE(state.dualSideB == 0);
        REQUIRE(state.channel.mode == OPMODE_FM);
    }
    SECTION("in standby, which listens to both sides")
    {
        state.dualOther.channel = cps_getDefaultChannel();
        state.dualOther.channel.rx_frequency = MEMORY;
        ui_dualForce(true);
        bool looked = false;
        for (int i = 0; i < 400; i++) {
            now += 25;
            ui_dualUpdate(false, &sync);
            looked = looked || state.dualAway;
        }
        REQUIRE_FALSE(looked);

        // Back home it does
        gateway_comeBack();
        for (int i = 0; (i < 400) && !state.dualAway; i++) {
            now += 25;
            ui_dualUpdate(false, &sync);
        }
        REQUIRE(state.dualAway);
        REQUIRE(relayTx_allowed() != 0);
        ui_dualForce(false);
        ui_dualUpdate(false, &sync);
        REQUIRE(relayTx_allowed() == 0);
    }
    SECTION("when the PC or a script changes the frequency")
    {
        const uint32_t f = MEMORY;
        uint8_t arg[8];
        memcpy(arg, &f, 4);
        memcpy(arg + 4, &f, 4);
        REQUIRE(hostlink_run(HOSTLINK_CMD_SET_FREQ, arg, sizeof(arg)) == 0);
        REQUIRE(state.channel.mode == OPMODE_FM);
        REQUIRE(state.channel.rx_frequency == MEMORY);
        now += 60000;
        gateway_run(now);
        REQUIRE(state.channel.rx_frequency == MEMORY);
    }
    end();
}

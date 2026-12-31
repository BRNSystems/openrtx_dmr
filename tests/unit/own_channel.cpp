/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdlib>
#include <cstring>
#include <unistd.h>

extern "C" {
#include "core/cps.h"
#include "core/gateway.h"
#include "core/hostlink.h"
#include "core/schedule.h"
#include "core/state.h"
#include "core/ui.h"
#include "interfaces/nvmem.h"
#include "ui/ui_default.h"
#include "ui/ui_dual.h"
#include "ui/ui_field.h"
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
    // A save the last test started
    while (state_settingsSaving())
        usleep(500);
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
    state.scheduleAway = false;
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
    CHECK(state.channel.mode == OPMODE_M17);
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
    CHECK(savedVfo() == HOME);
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

static rtxStatus_t config;

/*
 * As the UI thread hands the channel to the rtx.
 */
static void tuneRtx()
{
    config.opMode = state.channel.mode;
    config.rxFrequency = state.channel.rx_frequency;
    config.txFrequency = state.channel.tx_frequency;
    config.pttLocked = gateway_isAway() ? 1 : 0;
    rtx_configure(&config);
}

/*
 * Whether it transmits within some steps, and on which frequency.
 */
static freq_t transmits()
{
    for (int i = 0; i < 20; i++) {
        now += 5;
        rtx_task();
        if (rtx_isTransmitting())
            return rtx_getTxFrequency();
    }
    return 0;
}

TEST_CASE("The PTT is for the channel of the user", "[gateway][ptt]")
{
    static constexpr freq_t AWAY = 433475000;
    const uint8_t mode = GENERATE(OPMODE_M17, OPMODE_APRS);
    CAPTURE((int)mode);
    bool sync = false;

    start();
    leaveHome();
    config = rtx_getCurrentStatus();
    strcpy(config.source_address, "OM1ABC");
    // Another channel in the mode of the contact
    state.channel.mode = mode;
    state.channel.rx_frequency = AWAY;
    state.channel.tx_frequency = AWAY;
    tuneRtx();
    REQUIRE(transmits() == 0);

    emulator_state.PTTstatus = true;
    CHECK(transmits() == 0);

    // The channel comes back, the key still down
    state.channel.mode = OPMODE_M17;
    state.channel.rx_frequency = HOME;
    state.channel.tx_frequency = HOME;
    ui_updateFSM(&sync);
    CHECK_FALSE(gateway_isAway());
    CHECK(sync);
    CHECK(state.channel.mode == OPMODE_FM);
    tuneRtx();
    CHECK(transmits() == HOME);

    emulator_state.PTTstatus = false;
    end();
}

static constexpr freq_t NET = 433500000;

static void writeSchedule()
{
    static const char slot[] = "12:00,daily,30,433.5,Net\n";
    struct fsFile *f;

    fs_mkdir("/config");
    REQUIRE(fs_open(&f, SCHEDULE_FILE, FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, slot, strlen(slot)) == (int)strlen(slot));
    REQUIRE(fs_close(f) == 0);
}

/*
 * In the slot of another day: each is taken once.
 */
static void nextDay()
{
    static int8_t date = 0;

    date++;
    state.time = { 12, 1, 5, 1, date, 3, 26 };
}

/*
 * The slot begins, and the channel is quiet.
 */
static void tuneToNet(bool &sync)
{
    bool wake;

    writeSchedule();
    state.settings.scheduleTune = 1;
    state.settings.utc_timezone = 0;
    nextDay();
    for (int i = 0; (i < 400) && !state.scheduleAway; i++) {
        now += 25;
        _ui_scheduleTick(false, &wake, &sync);
    }
    REQUIRE(state.scheduleAway);
    REQUIRE(state.channel.rx_frequency == NET);
    REQUIRE_FALSE(state_txAllowed());
}

static bool onNet()
{
    return state.scheduleAway && !state_txAllowed();
}

static bool atHome(const freq_t frequency = HOME)
{
    return !state.scheduleAway && (state.channel.rx_frequency == frequency);
}

TEST_CASE("The radio listens to the channel of a schedule", "[schedule]")
{
    bool sync = false;
    bool wake;
    channel_t vfo;

    start();
    tuneToNet(sync);

    SECTION("when a scan begins")
    {
        ui_scanHostRequest(SCAN_REQUEST_START_VFO, &sync);
        REQUIRE(ui_scanRunning());
        ui_scanHostRequest(SCAN_REQUEST_STOP, &sync);
        CHECK(atHome());
    }
    SECTION("when the side of the dual watch changes")
    {
        state.dualOther.channel = cps_getDefaultChannel();
        state.dualRequest = DUAL_REQUEST_B;
        ui_dualUpdate(false, &sync);
        state.dualRequest = DUAL_REQUEST_A;
        ui_dualUpdate(false, &sync);
        CHECK(atHome());
    }
    SECTION("when the PC or a script changes the frequency")
    {
        const uint32_t f = MEMORY;
        uint8_t arg[8];
        memcpy(arg, &f, 4);
        memcpy(arg + 4, &f, 4);
        REQUIRE(hostlink_run(HOSTLINK_CMD_SET_FREQ, arg, sizeof(arg)) == 0);
        CHECK(atHome(MEMORY));
        _ui_scheduleTick(false, &wake, &sync);
        CHECK(atHome(MEMORY));
    }
    SECTION("when the PC or a script changes the mode")
    {
        const uint8_t mode = OPMODE_M17;
        REQUIRE(hostlink_run(HOSTLINK_CMD_SET_MODE, &mode, 1) == 0);
        CHECK(atHome());
        CHECK(state.channel.mode == OPMODE_M17);
    }
    SECTION("when the PC saves or reads the settings")
    {
        ui_hostVfoGet(false, &vfo);
        REQUIRE(vfo.rx_frequency == HOME);
        REQUIRE(state_saveSettingsNow(&vfo) == 0);
        REQUIRE(state_reloadSettings(nullptr) == 0);
        CHECK(savedVfo() == HOME);
        CHECK(onNet());
    }
    SECTION("when the settings are saved after a while")
    {
        state.settings.sqlLevel ^= 1;
        for (int i = 0; i < 200; i++) {
            now += 25;
            ui_flushSettings();
        }
        while (state_settingsSaving())
            usleep(500);
        CHECK(savedVfo() == HOME);
        CHECK(onNet());
    }
    SECTION("when its mode is changed with the macro menu")
    {
        // Nobody chose to stay
        state.channel.mode = OPMODE_M17;
        _ui_scheduleTick(true, &wake, &sync);
        CHECK(onNet());
    }
    SECTION("when a key is pressed on another screen")
    {
        kbd_msg_t msg;
        msg.value = 0;
        msg.keys = KEY_DOWN;
        state.ui_screen = MENU_CHANNEL;
        REQUIRE_FALSE(_ui_scheduleKey(msg, false, &sync));
        CHECK(atHome());
    }
    SECTION("until it is switched off")
    {
        ui_terminate();
        state_terminate();
        CHECK(savedVfo() == HOME);
    }

    state.settings.scheduleTune = 0;
    now += 60000;
    state.ui_screen = MAIN_VFO;
    for (int i = 0; i < 400; i++) {
        now += 25;
        _ui_scheduleTick(false, &wake, &sync);
    }
    rtx_terminate();
}

TEST_CASE("A schedule waits for a message of the user", "[schedule]")
{
    bool sync = false;
    bool wake;

    start();
    writeSchedule();
    state.settings.scheduleTune = 1;
    state.settings.utc_timezone = 0;
    nextDay();
    // Its mode waits for the channel, the UI goes back to FM after it
    rtx_requestSmsTx(SMS_TX_REQUEST_M17);
    rtx_task();
    for (int i = 0; i < 400; i++) {
        now += 25;
        _ui_scheduleTick(false, &wake, &sync);
    }
    CHECK_FALSE(state.scheduleAway);
    state.settings.scheduleTune = 0;
    _ui_scheduleTick(false, &wake, &sync);
    rtx_requestSmsTx(SMS_TX_REQUEST_CANCEL);
    rtx_task();
    rtx_terminate();
}

TEST_CASE("A VFO read from the file is the one in use", "[own_channel][vfo]")
{
    static constexpr freq_t FILE_A = 433600000;
    static constexpr freq_t FILE_B = 433700000;

    start();
    channel_t a = state.channel;
    a.rx_frequency = FILE_A;
    // Not what was saved last, for the volume is new in each section
    static freq_t runs = 0;
    a.tx_frequency = FILE_A + (++runs * 12500);
    state.settings.dualVfoB = state.channel;
    state.settings.dualVfoB.rx_frequency = FILE_B;
    state.settings.dualVfoB.fm.txToneEn = 1;
    REQUIRE(state_saveSettingsNow(&a) == 0);

    // Both sides are tuned elsewhere meanwhile
    state.settings.dualVfoB = state.channel;
    memset(&state.dualOther, 0, sizeof(state.dualOther));
    state.dualOther.channel = state.channel;
    state.dualOther.vfo = state.channel;
    const channel_t &other = state.dualOther.channel;

    SECTION("with side A shown")
    {
        state.dualSideB = 0;
        REQUIRE(state_reloadSettings(nullptr) == 0);
        CHECK(state.channel.rx_frequency == FILE_A);
        CHECK(other.rx_frequency == FILE_B);
        CHECK(other.fm.txToneEn == 1);
    }
    SECTION("with side B shown")
    {
        state.dualSideB = 1;
        REQUIRE(state_reloadSettings(nullptr) == 0);
        CHECK(state.channel.rx_frequency == FILE_B);
        CHECK(state.channel.fm.txToneEn == 1);
        CHECK(other.rx_frequency == FILE_A);
    }

    state.dualSideB = 0;
    end();
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

extern "C" {
#include "core/cps.h"
#include "core/fs.h"
#include "core/hostlink.h"
#include "core/hostlink_kiss.h"
#include "core/ook_presets.h"
#include "core/profile.h"
#include "core/settings_table.h"
#include "core/sstv_image.h"
#include "core/state.h"
#include "core/ui.h"
#include "interfaces/nvmem.h"
#include "interfaces/radio.h"
#include "ui/ui_default.h"
}
#include "protocols/data/ook.h"
#include "emulator.h"
#include "rtx/OpMode_APRS.hpp"
#include "rtx/OpMode_CW.hpp"
#include "rtx/OpMode_FM.hpp"
#include "rtx/OpMode_M17.hpp"
#include "rtx/OpMode_OOK.hpp"
#include "rtx/OpMode_POCSAG.hpp"
#include "rtx/OpMode_RTTY.hpp"
#include "rtx/OpMode_SSTV.hpp"
#include "rtx/rtx.h"

/*
 * Who may transmit where: docs/specs/tx-everywhere.md. The screens go through
 * ui_updateFSM(), the rest through state_txInhibits() as in the UI thread, into
 * the operating modes themselves. DMR has its own test, dmr_opmode.cpp.
 */
static constexpr freq_t HOME = 433450000;

static pthread_mutex_t rtxMutex = PTHREAD_MUTEX_INITIALIZER;
static long long now = 100000;
static rtxStatus_t status; ///< Of the mode, and of who asks the rtx thread.

extern "C" long long __wrap_getTick()
{
    return now;
}

extern "C" void __wrap_sleepFor(unsigned int, unsigned int)
{
}

extern "C" bool __wrap_rtx_channelQuiet()
{
    return true;
}

extern "C" rtxStatus_t __wrap_rtx_getCurrentStatus()
{
    return status;
}

// The emulator keys no carrier: one that lasts until it is stopped
static bool carrier;

extern "C" int radio_ookTransmit(const struct ook_pulse *, size_t)
{
    carrier = true;
    return 0;
}

extern "C" bool radio_ookActive()
{
    return carrier;
}

/*
 * A white picture of 4 x 4 for SSTV, 24 bits, rows of 12 bytes.
 */
static void writePicture()
{
    uint8_t bmp[54 + 48];
    struct fsFile *f;

    std::memset(bmp, 0xFF, sizeof(bmp));
    std::memset(bmp, 0, 54);
    bmp[0] = 'B';
    bmp[1] = 'M';
    bmp[2] = sizeof(bmp);
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = 4;
    bmp[22] = 4;
    bmp[26] = 1;
    bmp[28] = 24;
    bmp[34] = 48;
    REQUIRE(fs_open(&f, "/tx.bmp", FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, bmp, sizeof(bmp)) == (int)sizeof(bmp));
    REQUIRE(fs_close(f) == 0);
}

static void start()
{
    static bool opened = false;

    if (opened == false) {
        char dir[] = "/tmp/tx_everywhere_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        REQUIRE(fs_format() == 0);
        state_init();
        rtx_init(&rtxMutex);
        writePicture();
        opened = true;
    }

    state.channel = cps_getDefaultChannel();
    state.channel.rx_frequency = HOME;
    state.channel.tx_frequency = HOME;
    state.channel.mode = OPMODE_FM;
    state.vfo_channel = state.channel;
    state.charge = 100;
    state.txDisable = false;
    state.uiTxDisable = false;
    state.pttInMenus = 0;
    state.ownInMenus = 0;
    state.ui_screen = MAIN_VFO;
    state.standby = false;
    state.scheduleAway = false;
    state.smsReturnMode = OPMODE_NONE;
    state.settings.txInMenus = 0;
    state.settings.txOwn = TX_OWN_MAIN;
    state.settings.standbyTx = STANDBY_TX_OFF;
    state.settings.lockPtt = 0;
    state.settings.pin[0] = '\0';
    state.settings.converterOn = 0;
    state.settings.txLock = 0;
    state.settings.converterTx = 0;
    state.settings.converterOffset = 1000;
    std::strcpy(state.settings.callsign, "OM1ABC");

    char remote[] = "Gate,EV1527,0x12345,3,0,350,5";
    struct ookPreset preset;
    REQUIRE(ookPresets_parseLine(remote, &preset) == 0);
    ookPresets_setActive(&preset);
    emulator_state.PTTstatus = false;
    std::memset(&status, 0, sizeof(status));
}

/*
 * What rtx.h decided before there were the two settings.
 */
static bool oldTxDisabled(const rtxStatus_t &s)
{
    return s.txDisable || s.uiTxDisable || s.txRepliesOnly;
}

static bool oldReplyDisabled(const rtxStatus_t &s, const bool ownScreen)
{
    return s.txDisable || (s.uiTxDisable && !ownScreen);
}

static bool oldFileSend(const rtxStatus_t &s, const bool fileSend)
{
    return s.txDisable || s.txRepliesOnly || (s.uiTxDisable && !fileSend);
}

TEST_CASE("Without the settings the inhibits are those of before", "[rtx]")
{
    for (int bits = 0; bits < 8; bits++) {
        rtxStatus_t s = {};
        s.txDisable = bits & 1;
        s.uiTxDisable = (bits >> 1) & 1;
        s.txRepliesOnly = (bits >> 2) & 1;

        CHECK(rtx_txDisabled(&s) == oldTxDisabled(s));
        CHECK(rtx_overDisabled(&s) == oldFileSend(s, true));
        CHECK(rtx_ownTxDisabled(&s, false) == oldTxDisabled(s));
        for (const bool own : { false, true }) {
            CHECK(rtx_ownTxDisabled(&s, own) == oldFileSend(s, own));
            CHECK(rtx_replyDisabled(&s, own) == oldReplyDisabled(s, own));
            CHECK(rtx_txDisabledForFileSend(&s, own) == oldFileSend(s, own));
        }
    }
}

TEST_CASE("Nothing gets past txDisable", "[rtx]")
{
    for (int bits = 0; bits < 32; bits++) {
        rtxStatus_t s = {};
        s.txDisable = 1;
        s.uiTxDisable = bits & 1;
        s.txRepliesOnly = (bits >> 1) & 1;
        s.pttInMenus = (bits >> 2) & 1;
        s.ownInMenus = (bits >> 3) & 1;
        s.txOwnOnly = (bits >> 4) & 1;

        CHECK(rtx_txDisabled(&s));
        CHECK(rtx_overDisabled(&s));
        for (const bool own : { false, true }) {
            CHECK(rtx_ownTxDisabled(&s, own));
            CHECK(rtx_replyDisabled(&s, own));
            CHECK(rtx_txDisabledForFileSend(&s, own));
        }
    }
}

/*
 * Where the user is
 */

enum class Where {
    MAIN,
    MENU,
    LOCKED, ///< A main screen, its keys locked with Lock PTT.
    DARK,   ///< Standby, a menu left open.
};

enum class Hard {
    NONE,
    RX_ONLY,
    TX_DISABLE,
    SCHEDULE,
    CONVERTER,
    LOCK, ///< The setting tx_lock.
};

static void pressLock()
{
    kbd_msg_t msg;

    // MONI and 9 lock and unlock the keys
    msg.value = 0;
    msg.keys = KEY_MONI | KEY_9;
    ui_pushEvent(EVENT_KBD, msg.value);
    msg.value = 0;
    ui_pushEvent(EVENT_KBD, msg.value);
    bool sync;
    ui_updateFSM(&sync);
    ui_updateFSM(&sync);
}

/*
 * One step of the UI thread, as far as transmitting is concerned.
 */
static void uiStep()
{
    bool sync = false;

    ui_updateFSM(&sync);
    state_txInhibits(&status, &state.channel);
}

static void go(const Where where)
{
    state.settings.lockPtt = (where == Where::LOCKED);
    state.ui_screen = ((where == Where::MENU) || (where == Where::DARK)) ?
                          MENU_SETTINGS :
                          MAIN_VFO;
    state.standby = (where == Where::DARK);
    uiStep();
}

static void apply(const Hard hard)
{
    state.channel.rx_only = (hard == Hard::RX_ONLY);
    state.txDisable = (hard == Hard::TX_DISABLE);
    state.scheduleAway = (hard == Hard::SCHEDULE);
    state.settings.converterOn = (hard == Hard::CONVERTER);
    state.settings.txLock = (hard == Hard::LOCK);
}

/*
 * What transmits
 */

enum class By {
    PTT,
    OWN,
    ANSWER,
};

struct Source {
    const char *name;
    uint8_t opMode;
    By by;
    std::function<void()> ask;
    long long stepMs = 20; ///< Of the wait for it: a beacon takes its time.
};

static std::unique_ptr<OpMode> makeMode(const uint8_t opMode)
{
    switch (opMode) {
        case OPMODE_M17:
            return std::unique_ptr<OpMode>(new OpMode_M17());
        case OPMODE_RTTY:
            return std::unique_ptr<OpMode>(new OpMode_RTTY());
        case OPMODE_POCSAG:
            return std::unique_ptr<OpMode>(new OpMode_POCSAG());
        case OPMODE_APRS:
            return std::unique_ptr<OpMode>(new OpMode_APRS());
        case OPMODE_CW:
            return std::unique_ptr<OpMode>(new OpMode_CW());
        case OPMODE_SSTV:
            return std::unique_ptr<OpMode>(new OpMode_SSTV());
        case OPMODE_OOK:
            return std::unique_ptr<OpMode>(new OpMode_OOK());
        default:
            return std::unique_ptr<OpMode>(new OpMode_FM());
    }
}

static void press()
{
    emulator_state.PTTstatus = true;
}

static void kissFrame()
{
    static const uint8_t begin = HOSTLINK_KISS_START;
    // To APRS, from OM1ABC, UI, no layer 3, a status report
    static const uint8_t frame[] = {
        HOSTLINK_KISS_SEND, 0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0x60,
        0x9E, 0x9A, 0x62, 0x82, 0x84, 0x86, 0x61, 0x03, 0xF0, '>', 'h',
    };

    state.settings.kissTx = 1;
    REQUIRE(hostlink_run(HOSTLINK_CMD_KISS, &begin, 1) == 0);
    // Refused at once where it would not be sent
    const bool blocked = rtx_ownTxDisabled(&status, false);
    REQUIRE((hostlink_run(HOSTLINK_CMD_KISS, frame, sizeof(frame)) != 0)
            == blocked);
}

static std::function<void()> message(const uint8_t request)
{
    return [request]() {
        std::strcpy(state.messengerDestinationCall, "OM2XYZ");
        std::strcpy(state.messengerText, "HELLO");
        state.messengerDestination = 1234;
        std::strcpy(state.m17SmsDestination, "OM2XYZ");
        std::strcpy(state.m17SmsText, "hello");
        status.smsTxRequest = request;
    };
}

static void picture()
{
    REQUIRE(sstvImage_queue(nullptr, "/tx.bmp") == 0);
    status.smsTxRequest = SMS_TX_REQUEST_SSTV;
}

static void command()
{
    std::strcpy(status.m17Command, "UNLINK");
    status.m17CommandNow = 1;
    status.m17CommandGen++;
}

static const std::vector<Source> sources = {
    { "FM, PTT", OPMODE_FM, By::PTT, press },
    { "M17, PTT", OPMODE_M17, By::PTT, press },
    { "APRS, PTT", OPMODE_APRS, By::PTT, press },
    { "SSTV, PTT", OPMODE_SSTV, By::PTT, press },
    { "OOK, PTT", OPMODE_OOK, By::PTT, press },
    { "M17, message", OPMODE_M17, By::OWN, message(SMS_TX_REQUEST_M17) },
    { "M17, command", OPMODE_M17, By::OWN, command },
    { "APRS, message", OPMODE_APRS, By::OWN, message(SMS_TX_REQUEST_APRS) },
    { "APRS, KISS", OPMODE_APRS, By::OWN, kissFrame },
    { "APRS, beacon", OPMODE_APRS, By::OWN,
      []() { state.settings.aprsBeacon = 1; }, 1000 },
    { "RTTY, message", OPMODE_RTTY, By::OWN, message(SMS_TX_REQUEST_RTTY) },
    { "POCSAG, page", OPMODE_POCSAG, By::OWN,
      message(SMS_TX_REQUEST_POCSAG) },
    { "CW, message", OPMODE_CW, By::OWN, message(SMS_TX_REQUEST_CW) },
    { "SSTV, picture", OPMODE_SSTV, By::OWN, picture },
};

/*
 * A mode that receives, which is asked to transmit.
 */
struct Station {
    std::unique_ptr<OpMode> mode;

    explicit Station(const Source &source)
        : mode(makeMode(source.opMode))
    {
        emulator_state.PTTstatus = false;
        carrier = false;
        state.settings.aprsBeacon = 0;
        state.settings.cw_keying = CW_KEYING_AUDIO;
        state.gps_data.fix_quality = 1;
        state.gps_data.fix_type = FIX_TYPE_3D;
        state.gps_data.latitude = 48100000;
        state.gps_data.longitude = 17100000;
        const uint8_t gen = status.m17CommandGen;
        const rtxStatus_t inhibits = status;
        std::memset(&status, 0, sizeof(status));
        status.txDisable = inhibits.txDisable;
        status.uiTxDisable = inhibits.uiTxDisable;
        status.txRepliesOnly = inhibits.txRepliesOnly;
        status.pttInMenus = inhibits.pttInMenus;
        status.ownInMenus = inhibits.ownInMenus;
        status.txOwnOnly = inhibits.txOwnOnly;
        status.m17CommandGen = gen;
        status.opMode = source.opMode;
        status.rxFrequency = HOME;
        status.txFrequency = HOME;
        std::strcpy(status.source_address, "OM1ABC");
        mode->enable();
        for (int i = 0; i < 4; i++)
            step();
    }

    ~Station()
    {
        static const uint8_t end = HOSTLINK_KISS_STOP;

        mode->disable();
        status.opStatus = OFF;
        hostlink_run(HOSTLINK_CMD_KISS, &end, 1);
        emulator_state.PTTstatus = false;
    }

    void step(const long long ms = 20)
    {
        now += ms;
        mode->update(&status, false);
    }

    bool transmits(const Source &source)
    {
        source.ask();
        for (int i = 0; i < 40; i++) {
            step(source.stepMs);
            if (status.opStatus == TX)
                return true;
        }

        return false;
    }
};

/*
 * The table of the spec, written down once more.
 */
static bool expected(const By by, const Where where, const uint8_t opMode)
{
    const settings_t &s = state.settings;
    const bool ptt = (by == By::PTT);
    // SSTV has always transmitted from every screen
    const bool anywhere = (opMode == OPMODE_SSTV);

    switch (where) {
        case Where::MENU:
            return anywhere
                || (ptt ? (s.txInMenus != 0) : (s.txOwn != TX_OWN_MAIN));
        case Where::LOCKED:
            return !ptt && (s.txOwn != TX_OWN_MAIN);
        case Where::DARK:
            return (s.standbyTx == STANDBY_TX_ALL)
                || (!ptt && (s.txOwn == TX_OWN_DARK));
        default:
            return true;
    }
}

TEST_CASE("Every source, screen, setting and inhibit", "[rtx][ui][tx]")
{
    start();

    for (const Where where :
         { Where::MAIN, Where::MENU, Where::LOCKED, Where::DARK }) {
        if (where == Where::LOCKED) {
            go(Where::MAIN);
            pressLock();
        }
        for (const Source &source : sources) {
            state.channel.mode = source.opMode;
            // 2 x 3 choices of the settings, 3 of standby_tx, 6 inhibits
            for (int c = 0; c < (2 * 3 * 3 * 6); c++) {
                const Hard hard = static_cast<Hard>(c % 6);
                state.settings.standbyTx = (c / 6) % 3;
                state.settings.txOwn = (c / 18) % 3;
                state.settings.txInMenus = c / 54;
                apply(hard);
                go(where);

                const bool want = (hard == Hard::NONE)
                               && expected(source.by, where, source.opMode);
                Station station(source);
                INFO(source.name << ", where " << static_cast<int>(where)
                                 << ", tx_in_menus "
                                 << (int)state.settings.txInMenus
                                 << ", tx_own " << (int)state.settings.txOwn
                                 << ", standby_tx "
                                 << (int)state.settings.standbyTx
                                 << ", inhibit " << static_cast<int>(hard));
                REQUIRE(station.transmits(source) == want);

                // Refused early, as the rtx thread would
                if ((source.by == By::OWN) && (source.opMode != OPMODE_SSTV))
                    REQUIRE(state_txAllowed() == want);
            }
        }
        if (where == Where::LOCKED) {
            state.settings.lockPtt = 0;
            pressLock();
        }
    }
    apply(Hard::NONE);
}

TEST_CASE("Receive only is lifted by the keys of the radio alone", "[ui][tx]")
{
    start();
    settings_t &s = state.settings;
    REQUIRE(settings_setText(&s, SETTING_TX_LOCK, "1") == 0);

    // A file, the PC, a script, a profile
    CHECK(settings_setText(&s, SETTING_TX_LOCK, "0") == -EPERM);
    CHECK(settings_setNumber(&s, SETTING_TX_LOCK, 0) == -EPERM);
    settings_t home = s;
    home.txLock = 0;
    profile_apply(&s, &home, true);
    state_resetSettingsAndVfo();
    CHECK(s.txLock == 1);

    // Keys that come from the PC
    static const uint8_t key[] = { 0, 0, 0, 0, 0 };
    REQUIRE(hostlink_run(HOSTLINK_CMD_KEY, key, sizeof(key)) == 0);
    _ui_settingsListChange(SETTING_TX_LOCK, true);
    CHECK(s.txLock == 1);
    static const uint8_t ptt[] = { 1 };
    CHECK(hostlink_run(HOSTLINK_CMD_PTT, ptt, sizeof(ptt)) == -EPERM);

    now += 10000;
    _ui_settingsListChange(SETTING_TX_LOCK, true);
    CHECK(s.txLock == 0);
    _ui_settingsListChange(SETTING_TX_LOCK, false);
    CHECK(s.txLock == 1);
    s.txLock = 0;
}

TEST_CASE("Only the gateway sends on its channel", "[rtx][ui][tx][gateway]")
{
    start();
    state.settings.txInMenus = 1;
    state.settings.txOwn = TX_OWN_DARK;
    state.settings.standbyTx = STANDBY_TX_ALL;

    for (const Where where : { Where::MAIN, Where::MENU, Where::DARK }) {
        for (const Source &source : sources) {
            // The modes it may tune to; DMR in dmr_opmode.cpp
            if ((source.opMode != OPMODE_M17) && (source.opMode != OPMODE_APRS)
                && (source.opMode != OPMODE_POCSAG))
                continue;

            state.channel.mode = source.opMode;
            go(where);
            Station station(source);
            status.pttLocked = 1;
            const bool asked = (std::strstr(source.name, "message") != nullptr)
                            || (std::strstr(source.name, "page") != nullptr);
            INFO(source.name << ", where " << static_cast<int>(where));
            CHECK(station.transmits(source) == asked);
        }
    }
}

TEST_CASE("Answers go where the settings let them", "[rtx][ui][tx]")
{
    start();

    for (int c = 0; c < (3 * 3); c++) {
        state.settings.standbyTx = c % 3;
        state.settings.txOwn = c / 3;
        const bool dark = (state.settings.txOwn == TX_OWN_DARK);

        go(Where::MENU);
        CHECK(rtx_replyDisabled(&status, false)
              == (state.settings.txOwn == TX_OWN_MAIN));
        go(Where::DARK);
        CHECK(rtx_replyDisabled(&status, false)
              == ((state.settings.standbyTx == STANDBY_TX_OFF) && !dark));
    }
}

TEST_CASE("The screens where the PTT has another meaning", "[ui][tx]")
{
    start();
    state.settings.txInMenus = 1;
    state.settings.txOwn = TX_OWN_SCREENS;

    // LOW_BAT is left by the UI itself while the battery is charged
    for (int screen = 0; screen < LOW_BAT; screen++) {
        const bool own = (screen == MAIN_VFO_INPUT) || (screen == MENU_BACKUP)
                      || (screen == MENU_RESTORE);
        state.ui_screen = screen;
        uiStep();
        INFO("screen " << screen);
        CHECK(rtx_txDisabled(&status) == own);
        CHECK_FALSE(rtx_ownTxDisabled(&status, false));
    }

    state.ui_screen = LOW_BAT;
    uiStep();
    CHECK(rtx_txDisabled(&status));
    CHECK(rtx_ownTxDisabled(&status, false));
}

TEST_CASE("Without the settings only the main screens transmit", "[ui][tx]")
{
    start();

    for (int screen = 0; screen <= LOW_BAT; screen++) {
        const bool main = (screen == MAIN_VFO) || (screen == MAIN_MEM);
        state.ui_screen = screen;
        uiStep();
        INFO("screen " << screen);
        CHECK(status.uiTxDisable == !main);
        CHECK(rtx_txDisabled(&status) == !main);
        CHECK(rtx_ownTxDisabled(&status, false) == !main);
        CHECK(rtx_replyDisabled(&status, false) == !main);
        CHECK(state.ui_screen == screen);
    }
}

TEST_CASE("The PTT leaves a frequency being typed", "[ui][tx]")
{
    start();
    state.ui_screen = MAIN_VFO_INPUT;
    press();

    SECTION("not without the setting")
    {
        uiStep();
        CHECK(state.ui_screen == MAIN_VFO_INPUT);
        CHECK(rtx_txDisabled(&status));
    }
    SECTION("and transmits on the channel in use")
    {
        state.settings.txInMenus = 1;
        uiStep();
        CHECK(state.ui_screen == MAIN_VFO);
        CHECK(state.channel.tx_frequency == HOME);
        CHECK_FALSE(rtx_txDisabled(&status));
    }
    emulator_state.PTTstatus = false;
}

TEST_CASE("The macro menu is one like the others", "[ui][tx]")
{
    start();
    const bool allowed = GENERATE(false, true);
    state.settings.txInMenus = allowed;
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = KEY_MONI;
    ui_pushEvent(EVENT_KBD, msg.value);
    uiStep();
    CHECK(rtx_txDisabled(&status) == !allowed);
    CHECK(rtx_ownTxDisabled(&status, false));

    ui_pushEvent(EVENT_KBD, 0);
    uiStep();
    CHECK_FALSE(rtx_txDisabled(&status));
}

TEST_CASE("The PIN keeps the PTT off, and the rest if it is to", "[ui][tx]")
{
    start();
    const uint8_t own = GENERATE(TX_OWN_MAIN, TX_OWN_SCREENS);
    std::strcpy(state.settings.pin, "1234");
    ui_init();
    state.settings.txInMenus = 1;
    state.settings.txOwn = own;
    CHECK(state_uiBlocksPtt());

    for (const uint8_t screen : { MAIN_VFO, MENU_SETTINGS }) {
        state.ui_screen = screen;
        uiStep();
        CHECK(rtx_txDisabled(&status));
        CHECK(rtx_ownTxDisabled(&status, false) == (own == TX_OWN_MAIN));
    }

    state.settings.pin[0] = '\0';
    ui_init();
}

TEST_CASE("Each setting is for its own kind of transmission", "[ui][tx]")
{
    start();

    state.settings.txInMenus = 1;
    go(Where::MENU);
    CHECK_FALSE(rtx_txDisabled(&status));
    CHECK(rtx_ownTxDisabled(&status, false));
    CHECK_FALSE(state_txAllowed());

    state.settings.txInMenus = 0;
    state.settings.txOwn = TX_OWN_DARK;
    go(Where::MENU);
    CHECK(rtx_txDisabled(&status));
    CHECK_FALSE(rtx_ownTxDisabled(&status, false));
    CHECK(state_txAllowed());
}

/*
 * A transmission under way when the screen changes
 */

TEST_CASE("A PTT over goes on in a menu that allows it", "[rtx][ui][tx]")
{
    const Source &source = sources[GENERATE(range<size_t>(0, 14))];
    REQUIRE(sources.size() == 14);
    if ((source.opMode == OPMODE_SSTV) || (source.opMode == OPMODE_M17))
        return; // No menu ends these: SSTV is let through, M17 speech goes on
    const bool ptt = (source.by == By::PTT);

    start();
    state.channel.mode = source.opMode;
    go(Where::MAIN);
    Station station(source);
    REQUIRE(station.transmits(source));
    INFO(source.name);

    SECTION("with its setting")
    {
        state.settings.txInMenus = ptt;
        state.settings.txOwn = ptt ? TX_OWN_MAIN : TX_OWN_SCREENS;
        go(Where::MENU);
        station.step();
        CHECK(status.opStatus == TX);
        go(Where::MAIN);
        station.step();
        CHECK(status.opStatus == TX);
        if (ptt) {
            state.ui_screen = MENU_BACKUP;
            uiStep();
            station.step();
            CHECK(status.opStatus != TX);
        }
    }
    SECTION("not with the other one, nor without")
    {
        const bool other = GENERATE(false, true);
        state.settings.txInMenus = other && !ptt;
        state.settings.txOwn = (other && ptt) ? TX_OWN_DARK : TX_OWN_MAIN;
        go(Where::MENU);
        station.step();
        CHECK(status.opStatus != TX);
    }
}

TEST_CASE("The end of a message does not let the PTT follow it", "[rtx][tx]")
{
    start();
    state.settings.txOwn = TX_OWN_SCREENS;
    go(Where::MENU);

    for (const Source &source : sources) {
        if ((source.by != By::OWN) || (source.opMode == OPMODE_SSTV))
            continue;

        state.channel.mode = source.opMode;
        go(Where::MENU);
        Station station(source);
        INFO(source.name);
        REQUIRE(station.transmits(source));
        press();
        // Whatever it sends is cut, with the key still held
        status.txDisable = 1;
        for (int i = 0; (i < 200) && (status.opStatus == TX); i++)
            station.step();
        REQUIRE(status.opStatus != TX);
        state.settings.aprsBeacon = 0;
        status.txDisable = 0;
        for (int i = 0; i < 20; i++) {
            station.step();
            CHECK(status.opStatus != TX);
        }
    }
}

TEST_CASE("The mode of the user comes back after a message", "[ui][tx]")
{
    start();
    status = rtx_getCurrentStatus();
    bool sync = false;
    go(Where::MENU);

    const bool allowed = GENERATE(false, true);
    state.settings.txOwn = allowed ? TX_OWN_SCREENS : TX_OWN_MAIN;
    uiStep();
    state.channel.mode = OPMODE_RTTY;
    state.smsReturnMode = OPMODE_FM;
    status.opMode = OPMODE_RTTY;
    static uint32_t generation = 0;
    status.smsTxGeneration = ++generation;

    ui_pushEvent(EVENT_STATUS, 0);
    ui_updateFSM(&sync);
    CHECK(state.channel.mode == (allowed ? OPMODE_FM : OPMODE_RTTY));

    state.ui_screen = MAIN_VFO;
    ui_pushEvent(EVENT_STATUS, 0);
    ui_updateFSM(&sync);
    CHECK(state.channel.mode == OPMODE_FM);
}

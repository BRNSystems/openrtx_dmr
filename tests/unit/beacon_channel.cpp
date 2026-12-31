/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstring>

#include "core/aprs_beacon.h"
#include "core/state.h"
#include "core/tx_power.h"
#include "emulator.h"
#include "rtx/rtx.h"

/*
 * Beacons on the APRS frequency from other modes: the whole rtx, without its
 * thread.
 */
static constexpr freq_t HOME = 433450000;
static constexpr freq_t OTHER = 433550000;
static constexpr freq_t BEACON = 432500000;
static constexpr long long STEP_MS = 25;

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static rtxStatus_t config; ///< Of the UI, as in core/threads.c.
static long long now = 100000;

extern "C" long long __wrap_getTick()
{
    return now;
}

extern "C" void __wrap_sleepFor(unsigned int seconds, unsigned int mseconds)
{
    (void)seconds;
    (void)mseconds;
}

static void step()
{
    now += STEP_MS;
    rtx_task();
}

/**
 * Run until the radio is away or not, or a time is over.
 */
static bool runUntilAway(const bool away, const long long ms)
{
    for (const long long end = now + ms; now < end;) {
        step();
        if (rtx_beaconAway() == away)
            return true;
    }
    return false;
}

static bool runUntilTx(const long long ms)
{
    for (const long long end = now + ms; now < end;) {
        step();
        if (rtx_isTransmitting())
            return true;
    }
    return false;
}

static void start(const uint8_t mode)
{
    memset(&state.settings, 0, sizeof(state.settings));
    strcpy(state.settings.callsign, "OM1ABC");
    state.settings.sqlDbm = -100;
    state.settings.aprsBeacon = APRS_BEACON_30M;
    state.settings.aprsFrequency = BEACON;
    state.gps_data.fix_quality = FIX_QUALITY_GPS;
    state.gps_data.fix_type = FIX_TYPE_3D;
    state.gps_data.latitude = 48100000;
    state.gps_data.longitude = 17100000;
    state.scanReport.state = SCAN_REPORT_IDLE;
    emulator_state.RSSI = -125.0f;
    emulator_state.PTTstatus = false;
    // The last beacon is too long ago to matter: they stay in the OpMode
    now += 2 * 3600 * 1000;

    rtx_init(&mutex);
    config = rtx_getCurrentStatus();
    config.opMode = mode;
    config.pttLocked = 0;
    config.rxFrequency = HOME;
    config.txFrequency = HOME;
    config.bandwidth = BW_12_5;
    config.txPower = 1000;
    config.txPowerLevel = TX_POWER_1_W;
    config.sqlDbm = -100;
    strcpy(config.source_address, "OM1ABC");
    rtx_configure(&config);
    step();
}

static void end()
{
    emulator_state.PTTstatus = false;
    emulator_state.RSSI = -125.0f;
    state.gps_data.fix_quality = 0;
    rtx_terminate();
}

static void checkHome(const uint8_t mode)
{
    const rtxStatus_t status = rtx_getCurrentStatus();
    CHECK(status.opMode == mode);
    CHECK(status.rxFrequency == HOME);
    CHECK(status.txFrequency == HOME);
    CHECK(status.bandwidth == config.bandwidth);
    CHECK(status.txPower == config.txPower);
    CHECK(status.txPowerLevel == config.txPowerLevel);
    CHECK(status.pttLocked == 0);
    CHECK(status.aprsAway == 0);
}

TEST_CASE("A beacon from another mode", "[rtx][aprs][away]")
{
    const uint8_t mode = GENERATE(OPMODE_FM, OPMODE_M17, OPMODE_POCSAG);
    CAPTURE((int)mode);
    start(mode);
    state.settings.aprsPower = TX_POWER_50_MW + 1;
    state.settings.aprsWide = 1;
    const channel_t channel = state.channel;

    const long long quiet = now;
    REQUIRE(runUntilAway(true, 20000));
    CHECK((now - quiet) >= 5000);
    REQUIRE(runUntilTx(3000));
    const rtxStatus_t away = rtx_getCurrentStatus();
    CHECK(away.opMode == OPMODE_APRS);
    CHECK(away.txFrequency == BEACON);
    CHECK(away.rxFrequency == BEACON);
    CHECK(away.bandwidth == BW_25);
    CHECK(away.txPower == tx_power_level_mw(TX_POWER_50_MW));
#ifdef CONFIG_MASTER_TX_POWER
    CHECK(away.txPowerLevel == TX_POWER_50_MW);
#endif
    // Nothing of the state the settings file is made from
    CHECK(memcmp(&channel, &state.channel, sizeof(channel)) == 0);
    CHECK(config.aprsAway == 0);

    REQUIRE(runUntilAway(false, 10000));
    step();
    checkHome(mode);

    struct aprsBeaconStatus status;
    rtx_getBeaconStatus(&status);
    CHECK(status.sent);
    CHECK(status.hold == APRS_HOLD_NONE);
    CHECK(status.due == APRS_REASON_NONE);
    CHECK(status.waitMs > 29 * 60000);

    // One, not another
    CHECK_FALSE(runUntilAway(true, 60000));
    end();
}

TEST_CASE("Off as delivered, and off without a frequency", "[rtx][aprs][away]")
{
    start(OPMODE_FM);
    struct aprsBeaconStatus status;

    SECTION("no frequency")
    {
        state.settings.aprsFrequency = 0;
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_MODE);
    }
    SECTION("a frequency outside the bands")
    {
        state.settings.aprsFrequency = 300000000;
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_FREQUENCY);
    }
    SECTION("no beacons")
    {
        state.settings.aprsBeacon = APRS_BEACON_OFF;
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_OFF);
    }
    SECTION("no callsign")
    {
        state.settings.callsign[0] = '\0';
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_CALLSIGN);
    }
    SECTION("no position")
    {
        state.gps_data.fix_quality = 0;
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_POSITION);
    }
    SECTION("a scan")
    {
        state.scanReport.state = SCAN_REPORT_SEEK;
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_RADIO);
    }
    SECTION("a channel to receive only")
    {
        config.txDisable = 1;
        rtx_configure(&config);
        step();
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_TX);
    }
    SECTION("the gateway's channel")
    {
        config.pttLocked = 1;
        rtx_configure(&config);
        step();
        rtx_getBeaconStatus(&status);
        CHECK(status.hold == APRS_HOLD_RADIO);
    }
    CHECK_FALSE(runUntilAway(true, 30000));
    end();
}

TEST_CASE("The channel in use comes first", "[rtx][aprs][away]")
{
    start(OPMODE_FM);

    SECTION("a signal on it")
    {
        emulator_state.RSSI = -60.0f;
        CHECK_FALSE(runUntilAway(true, 20000));
        emulator_state.RSSI = -125.0f;
        const long long ended = now;
        REQUIRE(runUntilAway(true, 20000));
        CHECK((now - ended) >= 5000);
    }
    SECTION("the PTT")
    {
        emulator_state.PTTstatus = true;
        REQUIRE(runUntilTx(1000));
        CHECK_FALSE(runUntilAway(true, 20000));
        CHECK(rtx_getTxFrequency() == HOME);
    }
    end();
}

TEST_CASE("The PTT takes the radio back", "[rtx][aprs][away]")
{
    const bool sending = GENERATE(false, true);
    CAPTURE(sending);
    start(OPMODE_FM);
    REQUIRE(runUntilAway(true, 20000));
    if (sending) {
        REQUIRE(runUntilTx(3000));
        step();
    }

    emulator_state.PTTstatus = true;
    step();
    CHECK_FALSE(rtx_beaconAway());
    REQUIRE(runUntilTx(500));
    checkHome(OPMODE_FM);
    for (int i = 0; i < 200; i++) {
        step();
        REQUIRE(rtx_getTxFrequency() == HOME);
    }

    // The beacon follows, whole
    emulator_state.PTTstatus = false;
    REQUIRE(runUntilAway(true, 40000));
    REQUIRE(runUntilTx(3000));
    CHECK(rtx_getTxFrequency() == BEACON);
    struct aprsBeaconStatus status;
    rtx_getBeaconStatus(&status);
    if (sending)
        CHECK(status.last == APRS_REASON_AGAIN);
    end();
}

TEST_CASE("Another channel meanwhile", "[rtx][aprs][away]")
{
    const uint8_t mode = GENERATE(OPMODE_FM, OPMODE_M17, OPMODE_APRS);
    CAPTURE((int)mode);
    start(OPMODE_FM);
    REQUIRE(runUntilTx(20000));
    REQUIRE(rtx_beaconAway());

    config.opMode = mode;
    config.rxFrequency = OTHER;
    config.txFrequency = OTHER;
    rtx_configure(&config);
    for (int i = 0; i < 40; i++) {
        step();
        const rtxStatus_t status = rtx_getCurrentStatus();
        REQUIRE(status.opMode == mode);
        REQUIRE(status.txFrequency == OTHER);
        REQUIRE(status.opStatus != TX);
        REQUIRE(status.aprsAway == 0);
    }
    end();
}

TEST_CASE("A busy APRS channel is left again", "[rtx][aprs][away]")
{
    start(OPMODE_FM);
    REQUIRE(runUntilAway(true, 20000));
    emulator_state.RSSI = -60.0f;
    const long long left = now;
    REQUIRE(runUntilAway(false, 20000));
    CHECK((now - left) >= 5000);
    CHECK((now - left) <= 5100);
    checkHome(OPMODE_FM);

    emulator_state.RSSI = -125.0f;
    const long long back = now;
    REQUIRE(runUntilAway(true, 60000));
    CHECK((now - back) >= 29000);
    REQUIRE(runUntilTx(3000));
    end();
}

TEST_CASE("A message is not for the APRS frequency", "[rtx][aprs][away]")
{
    start(OPMODE_FM);
    REQUIRE(runUntilAway(true, 20000));
    strcpy(state.messengerDestinationCall, "OM2XYZ");
    strcpy(state.messengerText, "hello");
    rtx_requestSmsTx(SMS_TX_REQUEST_APRS);
    step();
    CHECK_FALSE(rtx_beaconAway());
    checkHome(OPMODE_FM);
    end();
}

TEST_CASE("In the APRS mode the channel in use is kept", "[rtx][aprs][away]")
{
    start(OPMODE_APRS);
    REQUIRE(runUntilTx(20000));
    CHECK(rtx_getTxFrequency() == HOME);
    CHECK_FALSE(rtx_beaconAway());
    end();
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "core/auto_tx.h"
#include "core/hostlink.h"
#include "core/hostlink_kiss.h"
#include "core/state.h"
#include "emulator.h"
#include "rtx/OpMode_APRS.hpp"
#include "rtx/rtx.h"

static constexpr long long STEP_MS = 500;

static long long now = 100000;
static rtxStatus_t status;
static unsigned int keyed; ///< Transmissions begun.

extern "C" long long __wrap_getTick()
{
    return now;
}

extern "C" void __wrap_radio_enableTx()
{
    keyed++;
}

extern "C" bool __wrap_rtx_channelQuiet()
{
    return true;
}

extern "C" rtxStatus_t __wrap_rtx_getCurrentStatus()
{
    return status;
}

static void run(OpMode_APRS &mode, const long long ms)
{
    for (const long long end = now + ms; now < end; now += STEP_MS)
        mode.update(&status, false);
}

static int kiss(const uint8_t *data, const size_t len)
{
    return hostlink_run(HOSTLINK_CMD_KISS, data, len);
}

TEST_CASE("APRS mode sends the gateway's message alone where it tuned to",
          "[aprs][gateway]")
{
    static const uint8_t begin = HOSTLINK_KISS_START;
    static const uint8_t end = HOSTLINK_KISS_STOP;
    OpMode_APRS mode;
    unsigned int later = 1;

    std::memset(&status, 0, sizeof(status));
    std::memset(&state.settings, 0, sizeof(state.settings));
    std::strcpy(state.settings.callsign, "OM1ABC");
    status.opMode = OPMODE_APRS;
    state.channel.mode = OPMODE_APRS;
    status.pttLocked = 1;
    mode.enable();
    run(mode, 500);
    keyed = 0;

    SECTION("a frame of a KISS program")
    {
        // To APRS, from OM1ABC, UI, no layer 3, a status report
        static const uint8_t frame[] = {
            HOSTLINK_KISS_SEND, 0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0x60,
            0x9E, 0x9A, 0x62, 0x82, 0x84, 0x86, 0x61, 0x03, 0xF0, '>', 'h',
        };
        state.settings.kissTx = 1;
        REQUIRE(kiss(&begin, 1) == 0);
        REQUIRE(kiss(frame, sizeof(frame)) == 0);
    }
    SECTION("a beacon")
    {
        state.settings.aprsBeacon = 1;
        state.gps_data.fix_quality = 1;
        state.gps_data.fix_type = FIX_TYPE_3D;
        state.gps_data.latitude = 48100000;
        state.gps_data.longitude = 17100000;
    }
    SECTION("the PTT")
    {
        // Held on, it has to be pressed again
        emulator_state.PTTstatus = true;
        later = 0;
        state.gps_data.fix_quality = 1;
        state.gps_data.fix_type = FIX_TYPE_3D;
    }
    run(mode, 30000);
    CHECK(keyed == 0);

    std::strcpy(state.messengerDestinationCall, "OM2XYZ");
    std::strcpy(state.messengerText, "forwarded");
    status.smsTxRequest = SMS_TX_REQUEST_APRS;
    run(mode, 1000);
    CHECK(keyed == 1);

    // What waited is sent on the channel of the user
    mode.disable();
    status.opStatus = OFF;
    status.pttLocked = 0;
    mode.enable();
    run(mode, 30000);
    CHECK(keyed == (1 + later));

    mode.disable();
    emulator_state.PTTstatus = false;
    kiss(&end, 1);
    state.gps_data.fix_quality = 0;
}

TEST_CASE("A beacon waits for the limit of automatic transmissions",
          "[aprs][autotx]")
{
    OpMode_APRS mode;

    std::memset(&status, 0, sizeof(status));
    std::memset(&state.settings, 0, sizeof(state.settings));
    std::strcpy(state.settings.callsign, "OM1ABC");
    status.opMode = OPMODE_APRS;
    state.channel.mode = OPMODE_APRS;
    state.settings.aprsBeacon = 1;
    state.settings.autoTxMinute = AUTO_TX_MINUTE_2;
    state.gps_data.fix_quality = 1;
    state.gps_data.fix_type = FIX_TYPE_3D;
    now += 3600000;
    keyed = 0;

    // Something else used it up
    CHECK(autoTx_take(now));
    CHECK(autoTx_take(now));
    mode.enable();
    run(mode, 50000);
    CHECK(keyed == 0);

    // A text of the user is not held back
    std::strcpy(state.messengerDestinationCall, "OM2XYZ");
    std::strcpy(state.messengerText, "now");
    status.smsTxRequest = SMS_TX_REQUEST_APRS;
    run(mode, 1000);
    CHECK(keyed == 1);

    run(mode, 30000);
    CHECK(keyed == 2);
    mode.disable();
    state.gps_data.fix_quality = 0;
}

TEST_CASE("APRS mode sends at 4800 baud", "[aprs]")
{
    OpMode_APRS mode;

    std::memset(&status, 0, sizeof(status));
    std::memset(&state.settings, 0, sizeof(state.settings));
    std::strcpy(state.settings.callsign, "OM1ABC");
    state.settings.aprs4800 = true;
    std::strcpy(state.messengerDestinationCall, "OM2XYZ");
    std::strcpy(state.messengerText, "Fast");
    status.opMode = OPMODE_APRS;
    state.channel.mode = OPMODE_APRS;
    mode.enable();
    run(mode, 500);
    keyed = 0;

    status.smsTxRequest = SMS_TX_REQUEST_APRS;
    run(mode, 60000);
    REQUIRE(keyed == 1);

    // The speed is changed while the mode is on
    state.settings.aprs4800 = false;
    status.smsTxRequest = SMS_TX_REQUEST_APRS;
    run(mode, 60000);
    REQUIRE(keyed == 2);
    mode.disable();
}

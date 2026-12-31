/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "rtx/overlog.h"

static constexpr uint32_t RX_FREQ = 145600000;
static constexpr uint32_t TX_FREQ = 145000000;

/*
 * A tracker fed with a status every 10 ms: each step advances the time and
 * returns whether an over ended.
 */
struct Feed {
    struct overLog ol;
    rtxStatus_t st;
    datetime_t time;
    long long now = 1000;
    struct eventRecord done;

    Feed()
    {
        memset(&st, 0, sizeof(st));
        memset(&time, 0, sizeof(time));
        time.year = 26;
        time.month = 12;
        time.date = 24;
        st.opMode = OPMODE_FM;
        st.opStatus = RX;
        st.rxFrequency = RX_FREQ;
        st.txFrequency = TX_FREQ;
        overlog_reset(&ol, 0);
    }

    // Run for ms, counting the records given
    int run(const long long ms, const rssi_t rssi = -90)
    {
        int records = 0;

        for (long long t = 0; t < ms; t += 10) {
            now += 10;
            if (overlog_update(&ol, &st, rssi, now, &time, &done))
                records++;
        }

        return records;
    }
};

TEST_CASE("Over log: a transmission", "[overlog]")
{
    Feed f;
    f.st.txPower = 5000;

    f.st.opStatus = TX;
    REQUIRE(f.run(3000) == 0);
    f.st.opStatus = RX;
    REQUIRE(f.run(20) == 1);

    REQUIRE(f.done.kind == EVENT_TX);
    REQUIRE(f.done.mode == OPMODE_FM);
    REQUIRE(f.done.frequency == TX_FREQ);
    REQUIRE(f.done.duration == 30);
    REQUIRE(f.done.info == 100);
    REQUIRE((f.done.time >> 26) == 26);
}

TEST_CASE("Over log: a reception survives short fades", "[overlog]")
{
    Feed f;

    f.st.rxActivity = 1;
    REQUIRE(f.run(2000, -100) == 0);
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS - 100) == 0);
    f.st.rxActivity = 1;
    REQUIRE(f.run(1000, -70) == 0);
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS + 100) == 1);

    REQUIRE(f.done.kind == EVENT_RX);
    REQUIRE(f.done.frequency == RX_FREQ);
    REQUIRE(f.done.level == -70);
    // Two seconds at -100 and one at -70
    REQUIRE(overlog_average(&f.done) == -90);
    // From the first to the last time heard
    REQUIRE(f.done.duration >= 38);
    REQUIRE(f.done.duration <= 39);
    REQUIRE(f.done.src[0] == '\0');
}

TEST_CASE("Over log: short overs are not recorded", "[overlog]")
{
    Feed f;

    f.st.rxActivity = 1;
    REQUIRE(f.run(OVERLOG_MIN_MS - 100) == 0);
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS + 100) == 0);

    f.st.opStatus = TX;
    REQUIRE(f.run(200) == 0);
    f.st.opStatus = RX;
    REQUIRE(f.run(100) == 0);
}

TEST_CASE("Over log: a retune or TX ends the reception", "[overlog]")
{
    Feed f;

    f.st.rxActivity = 1;
    REQUIRE(f.run(1000) == 0);
    f.st.rxFrequency = RX_FREQ + 12500;
    REQUIRE(f.run(10) == 1);
    REQUIRE(f.done.frequency == RX_FREQ);

    // The new channel is a new over, ended by the PTT
    REQUIRE(f.run(1000) == 0);
    f.st.opStatus = TX;
    REQUIRE(f.run(10) == 1);
    REQUIRE(f.done.frequency == RX_FREQ + 12500);
}

TEST_CASE("Over log: M17 caller and destination", "[overlog]")
{
    Feed f;
    f.st.opMode = OPMODE_M17;

    f.st.rxActivity = 1;
    REQUIRE(f.run(500) == 0);
    f.st.lsfOk = true;
    strcpy(f.st.M17_src, "OM1ABC");
    strcpy(f.st.M17_dst, "ALL");
    REQUIRE(f.run(1000) == 0);
    // The LSF fields cleared at the end of the call stay recorded
    f.st.lsfOk = false;
    f.st.M17_src[0] = '\0';
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS + 100) == 1);

    REQUIRE(f.done.mode == OPMODE_M17);
    REQUIRE(strncmp(f.done.src, "OM1ABC", EVENTLOG_PARTY_LEN) == 0);
    REQUIRE(strncmp(f.done.dst, "ALL", EVENTLOG_PARTY_LEN) == 0);
}

#ifdef CONFIG_DMR
TEST_CASE("Over log: DMR IDs and colour code", "[overlog]")
{
    Feed f;
    f.st.opMode = OPMODE_DMR;

    f.st.rxActivity = 1;
    f.st.dmrRxActive = 1;
    f.st.dmrRxSrc = 2308094;
    f.st.dmrRxDst = 91;
    f.st.dmrRxCc = 1;
    REQUIRE(f.run(2000) == 0);
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS + 100) == 1);

    REQUIRE(strncmp(f.done.src, "2308094", EVENTLOG_PARTY_LEN) == 0);
    REQUIRE(strncmp(f.done.dst, "91", EVENTLOG_PARTY_LEN) == 0);
    REQUIRE(f.done.info == 1);
}
#endif

TEST_CASE("Over log: received messages", "[overlog]")
{
    Feed f;
    f.st.opMode = OPMODE_APRS;
    f.st.smsRxGeneration = 1;
    f.st.smsRxTransport = 3;
    strcpy(f.st.smsRxSourceCall, "OM1XYZ-7");
    f.st.smsRxDestination = 1234;

    REQUIRE(f.run(10) == 1);
    REQUIRE(f.done.kind == EVENT_MESSAGE);
    REQUIRE(f.done.info == 3);
    REQUIRE(strncmp(f.done.src, "OM1XYZ-7", EVENTLOG_PARTY_LEN) == 0);
    REQUIRE(strncmp(f.done.dst, "1234", EVENTLOG_PARTY_LEN) == 0);

    // Once per message
    REQUIRE(f.run(100) == 0);
}

TEST_CASE("Over log: the average of DMR shares a byte", "[overlog]")
{
    Feed f;

    f.st.opMode = OPMODE_DMR;
    f.st.rxActivity = 1;
    REQUIRE(f.run(1000, -80) == 0);
    REQUIRE(f.run(1000, -90) == 0);
    f.st.rxActivity = 0;
    REQUIRE(f.run(OVERLOG_HOLD_MS + 100) == 1);

    REQUIRE(f.done.level == -80);
    REQUIRE((f.done.info & 0x8F) == 0);
    // -85, in steps of 2 dB below -80
    REQUIRE(overlog_average(&f.done) == -86);

    f.done.info = 5;
    REQUIRE(overlog_average(&f.done) == 0);
}

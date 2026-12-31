/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "rtx/overlog.h"

/* Built on its own: the Linux target has no CONFIG_SELCALL */

uint32_t eventlog_packTime(const datetime_t *)
{
    return 1;
}

TEST_CASE("Over log: the 5-tone ID of the caller", "[overlog][selcall]")
{
    struct overLog ol;
    struct eventRecord done;
    rtxStatus_t status = {};
    datetime_t time = {};
    long long now = 1000;
    int records = 0;

    auto run = [&](const long long ms) {
        for (long long t = 0; t < ms; t += 10) {
            now += 10;
            records += overlog_update(&ol, &status, -90, now, &time, &done);
        }
    };

    overlog_reset(&ol, 0);
    status.opMode = OPMODE_FM;
    status.opStatus = RX;
    status.rxActivity = 1;
    run(2000);

    SECTION("during the signal")
    {
        memcpy(status.fmRxId, "12345", 6);
        run(100);
        status.fmRxId[0] = '\0';
        status.rxActivity = 0;
    }
    SECTION("just after it, sent at PTT release")
    {
        status.rxActivity = 0;
        run(50);
        memcpy(status.fmRxId, "12345", 6);
    }

    run(OVERLOG_HOLD_MS + 100);
    REQUIRE(records == 1);
    REQUIRE(strcmp(done.src, "12345") == 0);

    // The next over is by somebody else
    status.fmRxId[0] = '\0';
    status.rxActivity = 1;
    run(2000);
    status.rxActivity = 0;
    run(OVERLOG_HOLD_MS + 100);
    REQUIRE(records == 2);
    REQUIRE(done.src[0] == '\0');
}

TEST_CASE("Over log: the ship number of a long ATIS ID", "[overlog][selcall]")
{
    static constexpr char ATIS[] = "9000031234";
    struct overLog ol;
    struct eventRecord done;
    rtxStatus_t status = {};
    datetime_t time = {};

    overlog_reset(&ol, 0);
    status.opMode = OPMODE_FM;
    status.opStatus = RX;
    status.rxActivity = 1;
    REQUIRE_FALSE(overlog_update(&ol, &status, -90, 1000, &time, &done));
    REQUIRE_FALSE(overlog_update(&ol, &status, -90, 3000, &time, &done));
    memcpy(status.fmRxId, ATIS, sizeof(ATIS));
    status.rxActivity = 0;
    REQUIRE_FALSE(overlog_update(&ol, &status, -90, 3010, &time, &done));
    REQUIRE(overlog_update(&ol, &status, -90, 3010 + 2 * OVERLOG_HOLD_MS, &time,
                           &done));
    REQUIRE(memcmp(done.src, "000031234", EVENTLOG_PARTY_LEN) == 0);
}

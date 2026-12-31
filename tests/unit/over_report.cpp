/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

#include "core/cps.h"
#include "core/over_report.h"
#include "core/settings.h"
#include "rtx/rtx.h"

static struct eventRecord fmOver(const uint16_t tenths, const int8_t peak,
                                 const int8_t average)
{
    struct eventRecord rec;

    memset(&rec, 0, sizeof(rec));
    rec.kind = EVENT_RX;
    rec.mode = OPMODE_FM;
    rec.duration = tenths;
    rec.level = peak;
    rec.info = (uint8_t)average;
    return rec;
}

static std::string lineOf(const struct eventRecord &rec)
{
    char buf[OVER_REPORT_LINE_SIZE];

    overReport_line(buf, sizeof(buf), &rec);
    return buf;
}

TEST_CASE("Over report says length and levels", "[over_report]")
{
    REQUIRE(lineOf(fmOver(42, -88, -95)) == "4.2 s avg -95 max -88 dBm");
    REQUIRE(lineOf(fmOver(599, -88, -95)) == "59.9 s avg -95 max -88 dBm");
    REQUIRE(lineOf(fmOver(1250, -88, -95)) == "2:05 avg -95 max -88 dBm");

    // The longest one is not cut
    REQUIRE(lineOf(fmOver(UINT16_MAX, -128, -128))
            == "109:13 avg -128 max -128 dBm");
}

TEST_CASE("Over report without an average", "[over_report]")
{
    REQUIRE(lineOf(fmOver(10, -70, 0)) == "1.0 s max -70 dBm");
}

TEST_CASE("Over report of a DMR call", "[over_report]")
{
    struct eventRecord rec = fmOver(30, -80, 0);

    rec.mode = OPMODE_DMR;
    // Colour code 1, average 3 steps of 2 dB below the strongest
    rec.info = 1 | (4 << 4);
    REQUIRE(lineOf(rec) == "3.0 s avg -86 max -80 dBm");
}

TEST_CASE("Over report picks the newest reception", "[over_report]")
{
    struct eventRecord recs[3] = {
        fmOver(1, -1, -1),
        fmOver(2, -2, -2),
        fmOver(3, -3, -3),
    };

    REQUIRE(overReport_newest(recs, 0) == nullptr);
    REQUIRE(overReport_newest(recs, 3) == &recs[0]);
    recs[0].kind = EVENT_TX;
    recs[1].kind = EVENT_MESSAGE;
    REQUIRE(overReport_newest(recs, 3) == &recs[2]);
    REQUIRE(overReport_newest(recs, 2) == nullptr);
}

TEST_CASE("Over report stays as long as chosen", "[over_report]")
{
    REQUIRE(overReport_shownMs(OVER_REPORT_5S) == 5000);
    REQUIRE(overReport_shownMs(OVER_REPORT_10S) == 10000);
    REQUIRE(overReport_shownMs(OVER_REPORT_NEXT) == 0);
}

TEST_CASE("Event log time as seconds", "[over_report]")
{
    datetime_t t;

    memset(&t, 0, sizeof(t));
    t.year = 26;
    t.month = 12;
    t.date = 31;
    t.hour = 23;
    t.minute = 59;
    t.second = 58;
    REQUIRE(eventlog_seconds(eventlog_packTime(&t)) == datetime_toSeconds(&t));
    REQUIRE(eventlog_seconds(0) == 0);
}

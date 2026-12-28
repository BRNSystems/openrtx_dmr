/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <string>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/gps_survey.h"
#include "core/settings.h"
#include "rtx/rtx.h"

static const std::string HEADER =
    "time,latitude,longitude,frequency,mode,rssi,open\n";

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/survey_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::string content(const char *path)
{
    char buf[2048];
    struct fsFile *file;

    if (fs_open(&file, path, FS_O_READ) < 0)
        return "";
    const int len = fs_read(file, buf, sizeof(buf));
    fs_close(file);
    REQUIRE(len >= 0);
    return std::string(buf, len);
}

static gps_t fix(uint8_t hour, uint8_t minute, uint8_t second)
{
    gps_t gps = {};

    gps.fix_quality = 1;
    gps.latitude = -48148600;
    gps.longitude = 17000001;
    gps.timestamp.year = 26;
    gps.timestamp.month = 12;
    gps.timestamp.date = 28;
    gps.timestamp.hour = hour;
    gps.timestamp.minute = minute;
    gps.timestamp.second = second;
    return gps;
}

static struct surveyReading fm(int16_t rssi, bool open)
{
    struct surveyReading r = {};

    r.frequency = 145600000;
    r.rssi = rssi;
    r.mode = OPMODE_FM;
    r.open = open;
    r.receiving = true;
    return r;
}

static void update(const gps_t &gps, const struct surveyReading &r,
                   uint8_t mode = GPS_SURVEY_5S)
{
    gpsSurvey_update(&gps, &r, mode);
}

TEST_CASE("A survey writes the mean level of a period", "[gps][survey]")
{
    freshVolume();
    update(fix(10, 0, 0), fm(-50, true)); // of the channel before
    update(fix(10, 0, 1), fm(-100, false));
    update(fix(10, 0, 3), fm(-90, true));
    update(fix(10, 0, 5), fm(-80, false));
    REQUIRE(content("/signal/20261228.csv") == "");
    update(fix(10, 0, 6), fm(-80, false), GPS_SURVEY_OFF);

    const std::string line = "2026-12-28T10:00:05Z,-48.148600,17.000001,"
                             "145600000,fm,-90,1\n";
    REQUIRE(content("/signal/20261228.csv") == HEADER + line);

    // Later lines follow, with one header
    update(fix(11, 0, 0), fm(-70, false));
    update(fix(11, 0, 5), fm(-70, false));
    REQUIRE(gpsSurvey_flush() == 0);
    REQUIRE(content("/signal/20261228.csv")
            == HEADER + line
                   + "2026-12-28T11:00:05Z,-48.148600,17.000001,"
                     "145600000,fm,-70,0\n");
    update(fix(11, 0, 6), fm(-70, false), GPS_SURVEY_OFF);
}

TEST_CASE("A survey restarts on a change", "[gps][survey]")
{
    struct surveyReading other = fm(-60, true);
    struct surveyReading tx = fm(-60, true);

    freshVolume();
    other.frequency = 433475000;
    tx.receiving = false;

    // A scan never stays long enough
    for (int i = 0; i < 30; i++)
        update(fix(10, 0, i), (i % 2) ? other : fm(-100, false));
    // Nor does a transmission leave a line
    for (int i = 30; i < 50; i++)
        update(fix(10, 0, i), (i % 3) ? fm(-100, false) : tx);
    gps_t lost = fix(10, 0, 50);
    lost.fix_quality = 0;
    update(lost, fm(-100, false));

    REQUIRE(content("/signal/20261228.csv") == "");
}

TEST_CASE("A survey does not mix readings over a gap", "[gps][survey]")
{
    freshVolume();
    update(fix(10, 0, 0), fm(-50, true));
    update(fix(10, 0, 1), fm(-50, true));
    update(fix(12, 0, 0), fm(-100, false)); // GPS off and on again
    update(fix(12, 0, 5), fm(-100, false));
    update(fix(9, 0, 0), fm(-50, true));    // clock set back
    REQUIRE(gpsSurvey_flush() == 0);

    const std::string text = content("/signal/20261228.csv");
    REQUIRE(text.find("T12:00:05Z") != std::string::npos);
    REQUIRE(text.find(",-100,0\n") != std::string::npos);
    REQUIRE(text.find("-50") == std::string::npos);
    update(fix(9, 0, 1), fm(-50, true), GPS_SURVEY_OFF);
}

TEST_CASE("A survey goes over midnight", "[gps][survey]")
{
    gps_t next = fix(0, 0, 2);
    next.timestamp.date = 29;

    freshVolume();
    update(fix(23, 59, 50), fm(-100, false));
    update(fix(23, 59, 57), fm(-100, false));
    update(next, fm(-100, false));
    REQUIRE(gpsSurvey_flush() == 0);
    REQUIRE(content("/signal/20261228.csv").size() > HEADER.size());
    REQUIRE(content("/signal/20261229.csv").find("T00:00:02Z")
            != std::string::npos);
    update(next, fm(-100, false), GPS_SURVEY_OFF);

    REQUIRE(fs_unmount() == 0);
    update(fix(1, 0, 0), fm(-1, false));
    update(fix(1, 0, 9), fm(-1, false));
    REQUIRE(gpsSurvey_flush() < 0);
    REQUIRE(gpsSurvey_flush() == 0);
}

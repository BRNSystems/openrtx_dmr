/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/battery_log.h"
#include "core/csv_log.h"
#include "core/fs.h"

/*
 * A new empty volume, in a directory of its own.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/csv_log_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void addMinutes(struct batteryTrend &trend, const int minutes,
                       const uint8_t charge)
{
    for (int i = 0; i < minutes; i++)
        batteryTrend_add(&trend, charge);
}

TEST_CASE("The time left follows the use", "[battery]")
{
    struct batteryTrend trend = {};

    batteryTrend_add(&trend, 90);
    REQUIRE(batteryTrend_minutesLeft(&trend) == -EAGAIN);

    SECTION("nothing is told too early")
    {
        addMinutes(trend, 19, 80);
        REQUIRE(batteryTrend_minutesLeft(&trend) == -EAGAIN);
        addMinutes(trend, 1, 80);
        REQUIRE(batteryTrend_minutesLeft(&trend) == 160);
    }

    SECTION("nor while next to nothing was used")
    {
        addMinutes(trend, 200, 88);
        REQUIRE(batteryTrend_minutesLeft(&trend) == -EAGAIN);
    }

    SECTION("a charged battery starts again")
    {
        addMinutes(trend, 60, 50);
        REQUIRE(batteryTrend_minutesLeft(&trend) == 75);
        addMinutes(trend, 1, 55);
        REQUIRE(batteryTrend_minutesLeft(&trend) == -EAGAIN);
        REQUIRE(trend.start == 55);
    }

    SECTION("only the last hours count")
    {
        // 1 % an hour for ten hours, then 10 % an hour for five
        for (uint8_t hour = 0; hour < 10; hour++)
            addMinutes(trend, 60, (uint8_t)(89 - hour));
        for (uint8_t minute = 1; minute <= 50; minute++)
            addMinutes(trend, 6, (uint8_t)(80 - minute));
        const int left = batteryTrend_minutesLeft(&trend);
        REQUIRE(left > 170);
        REQUIRE(left < 190);
    }
}

TEST_CASE("The battery history is a ring of one day", "[battery]")
{
    struct batteryTrend trend = {};

    batteryTrend_add(&trend, 100);
    REQUIRE(trend.count == 1);
    addMinutes(trend, 14, 90);
    REQUIRE(trend.count == 1);
    addMinutes(trend, 1, 90);
    REQUIRE(trend.count == 2);
    REQUIRE(batteryTrend_sample(&trend, 0) == 90);
    REQUIRE(batteryTrend_sample(&trend, 1) == 100);

    addMinutes(trend, 3 * 24 * 60, 40);
    REQUIRE(trend.count == BATTERY_HISTORY);
    REQUIRE(batteryTrend_sample(&trend, BATTERY_HISTORY - 1) == 40);
}

TEST_CASE("The battery log goes to a file", "[battery]")
{
    static const uint32_t MINUTE = 60000;
    char text[512] = {};
    struct fsFile *file;

    freshVolume();

    batteryLog_update(7600, 64, MINUTE, 86400, true, true);
    // Not again before the next minute, whose highest charge counts
    batteryLog_update(7100, 20, MINUTE + 1000, 86401, true, true);
    batteryLog_update(7590, 63, (2 * MINUTE), 86460, true, true);
    batteryLog_flush();

    REQUIRE(fs_open(&file, "/log/battery.csv", FS_O_READ) == 0);
    REQUIRE(fs_read(file, text, sizeof(text) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    REQUIRE(strcmp(text, "time,mv,percent\n"
                         "2000-01-02T00:00:00Z,7600,64\n"
                         "2000-01-02T00:01:00Z,7590,63\n")
            == 0);

    // The header only once
    batteryLog_update(7500, 60, (3 * MINUTE), 0, true, true);
    batteryLog_flush();
    REQUIRE(fs_open(&file, "/log/battery.csv", FS_O_READ) == 0);
    memset(text, 0, sizeof(text));
    REQUIRE(fs_read(file, text, sizeof(text) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    REQUIRE(strstr(text, "\n,7500,60\n") != nullptr);
    REQUIRE(strstr(text + 1, "time,mv") == nullptr);
    REQUIRE(fs_unmount() == 0);
}

TEST_CASE("The battery log is written without a quiet moment", "[battery]")
{
    static const uint32_t MINUTE = 60000;
    static const uint32_t HOURS = 100 * MINUTE; // After the other tests
    struct fsInfo info;

    freshVolume();
    for (uint32_t i = 0; i <= 10; i++) {
        REQUIRE(fs_stat("/log/battery.csv", &info) == -ENOENT);
        batteryLog_update(7600, 64, HOURS + (i * MINUTE), 0, true, false);
    }

    // Ten lines and the header; the eleventh waits
    REQUIRE(fs_stat("/log/battery.csv", &info) == 0);
    REQUIRE(info.size == (16 + (10 * 9)));
    batteryLog_flush();
    REQUIRE(fs_unmount() == 0);
}

TEST_CASE("A full log is set aside", "[battery]")
{
    static char block[4096];
    struct fsInfo info;

    freshVolume();
    memset(block, 'x', sizeof(block) - 1);
    for (size_t i = 0; i <= (CSV_LOG_MAX / sizeof(block)); i++)
        REQUIRE(csvLog_append("t", "h\n", block) == 0);
    REQUIRE(fs_stat("/log/t.old", &info) == -ENOENT);
    REQUIRE(csvLog_append("t", "h\n", "y\n") == 0);
    REQUIRE(fs_stat("/log/t.old", &info) == 0);
    REQUIRE(fs_stat("/log/t.csv", &info) == 0);
    REQUIRE(info.size == 4);
    REQUIRE(fs_unmount() == 0);
}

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
#include "core/fox_history.h"
#include "core/fs.h"
#include "core/settings.h"

static constexpr uint32_t SPAN = 60000;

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

TEST_CASE("The history keeps the strongest level of each column", "[fox]")
{
    struct foxHistory h = {};

    foxHistory_add(&h, -100, FOX_HISTORY_1M, 1000);
    foxHistory_add(&h, -80, FOX_HISTORY_1M, 1100);
    foxHistory_add(&h, -90, FOX_HISTORY_1M, 1200);
    REQUIRE(foxHistory_column(&h, 0) == -80);
    REQUIRE(foxHistory_column(&h, 1) == FOX_HISTORY_NOTHING);

    // Columns of 468 ms: two passed, nothing was measured in one
    foxHistory_add(&h, -70, FOX_HISTORY_1M, 1000 + (2 * 468));
    REQUIRE(foxHistory_column(&h, 0) == -70);
    REQUIRE(foxHistory_column(&h, 1) == FOX_HISTORY_NOTHING);
    REQUIRE(foxHistory_column(&h, 2) == -80);

    SECTION("another span starts again")
    {
        foxHistory_add(&h, -60, FOX_HISTORY_5M, 2000);
        REQUIRE(foxHistory_column(&h, 0) == -60);
        REQUIRE(foxHistory_column(&h, 2) == FOX_HISTORY_NOTHING);
    }

    SECTION("so does a long pause")
    {
        foxHistory_add(&h, -60, FOX_HISTORY_1M, 2000 + SPAN);
        REQUIRE(foxHistory_column(&h, 0) == -60);
        REQUIRE(foxHistory_column(&h, 2) == FOX_HISTORY_NOTHING);
    }

    SECTION("the ring is full after the span")
    {
        for (uint32_t t = 2000; t < (2000 + (2 * SPAN)); t += 100)
            foxHistory_add(&h, -50, FOX_HISTORY_1M, t);
        REQUIRE(foxHistory_column(&h, FOX_HISTORY_COLUMNS - 1) == -50);
        REQUIRE(foxHistory_column(&h, FOX_HISTORY_COLUMNS)
                == FOX_HISTORY_NOTHING);
    }

    SECTION("levels out of range are held")
    {
        foxHistory_add(&h, -200, FOX_HISTORY_5M, 3000);
        REQUIRE(foxHistory_column(&h, 0) == -127);
        foxHistory_add(&h, 200, FOX_HISTORY_5M, 3000);
        REQUIRE(foxHistory_column(&h, 0) == 127);
    }
}

TEST_CASE("The log of a hunt", "[fox]")
{
    static char text[4096];
    gps_t gps = {};
    struct foxReading reading = { 86400, 145500000, -101, nullptr };
    struct fsFile *file;
    struct fsInfo info;

    freshVolume();

    foxLog_update(false, &reading, 0);
    REQUIRE(fs_stat("/log/foxhunt.csv", &info) == -ENOENT);

    foxLog_update(true, &reading, 0);
    foxLog_update(true, &reading, 999); // Too early
    gps.fix_quality = FIX_QUALITY_GPS;
    gps.latitude = 50123456;
    gps.longitude = -5000;
    reading.gps = &gps;
    foxLog_update(true, &reading, 1000);
    foxLog_update(false, &reading, 1001);

    REQUIRE(fs_open(&file, "/log/foxhunt.csv", FS_O_READ) == 0);
    REQUIRE(fs_read(file, text, sizeof(text) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    REQUIRE(strcmp(text, "time,hz,dbm,latitude,longitude\n"
                         "2000-01-02T00:00:00Z,145500000,-101,,\n"
                         "2000-01-02T00:00:00Z,145500000,-101,50.123456,"
                         "-0.005000\n")
            == 0);

    // Written on the way too, no line lost
    for (uint32_t i = 0; i < 40; i++)
        foxLog_update(true, &reading, i * 1000);
    foxLog_update(false, &reading, 0);
    REQUIRE(fs_open(&file, "/log/foxhunt.csv", FS_O_READ) == 0);
    memset(text, 0, sizeof(text));
    REQUIRE(fs_read(file, text, sizeof(text) - 1) > 0);
    REQUIRE(fs_close(file) == 0);
    size_t count = 0;
    for (const char *p = text; *p != '\0'; p++)
        count += (*p == '\n') ? 1 : 0;
    REQUIRE(count == 43);
    REQUIRE(fs_unmount() == 0);
}

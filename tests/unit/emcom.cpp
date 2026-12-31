/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>

extern "C" {
#include "core/cps.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"
}
#include "core/datetime.h"
#include "core/fs.h"
#include "core/pace.h"
#include "core/roll_call.h"
#include "core/schedule.h"
#include "core/tune_target.h"

static constexpr uint32_t MINUTE = 60;
static constexpr uint32_t HOUR = 3600;
static constexpr uint32_t DAY = 86400;

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char cwd[PATH_MAX];
        char dir[PATH_MAX];
        REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
        REQUIRE(snprintf(dir, sizeof(dir), "%s/emcom_test_XXXXXX", cwd)
                < static_cast<int>(sizeof(dir)));
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();

        // Three channels, the second slot empty
        const std::string path = std::string(dir) + "/test.rtxc";
        FILE *file = fopen(path.c_str(), "wb");
        REQUIRE(file != nullptr);
        cps_header_t header = {};
        header.magic = CPS_MAGIC;
        header.version_number = CPS_VERSION_NUMBER;
        header.ch_count = 3;
        channel_t channels[3];
        for (channel_t &channel : channels)
            channel = cps_getDefaultChannel();
        strcpy(channels[0].name, "Simplex");
        strcpy(channels[2].name, "Local repeater");
        channels[2].rx_frequency = 145600000;
        channels[2].tx_frequency = 145000000;
        REQUIRE(fwrite(&header, sizeof(header), 1, file) == 1);
        REQUIRE(fwrite(channels, sizeof(channels), 1, file) == 1);
        fclose(file);
        std::string name = path;
        REQUIRE(cps_open(&name[0]) == 0);
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *file;

    const int ret = fs_mkdir("/config");
    REQUIRE(((ret == 0) || (ret == -EEXIST)));
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, text.data(), text.size())
            == static_cast<int>(text.size()));
    REQUIRE(fs_close(file) == 0);
}

static std::string readFile(const char *path)
{
    struct fsFile *file;
    char buf[1024];

    REQUIRE(fs_open(&file, path, FS_O_READ) == 0);
    const int got = fs_read(file, buf, sizeof(buf));
    REQUIRE(got >= 0);
    REQUIRE(fs_close(file) == 0);
    return std::string(buf, static_cast<size_t>(got));
}

static uint32_t at(uint8_t year, int8_t month, int8_t date, int8_t hour,
                   int8_t minute)
{
    datetime_t time = {};

    time.year = year;
    time.month = month;
    time.date = date;
    time.hour = hour;
    time.minute = minute;
    return datetime_toSeconds(&time);
}

static struct scheduleEntry parsed(const char *text)
{
    struct scheduleEntry entry;
    char line[160];

    snprintf(line, sizeof(line), "%s", text);
    INFO(text);
    REQUIRE(schedule_parseLine(line, &entry) == 0);
    return entry;
}

static int parseResult(const char *text)
{
    struct scheduleEntry entry;
    char line[160];

    snprintf(line, sizeof(line), "%s", text);
    return schedule_parseLine(line, &entry);
}

TEST_CASE("Tune targets: frequencies", "[emcom]")
{
    channel_t ch;
    int32_t position = 0;

    freshVolume();
    REQUIRE(tuneTarget_find("145.500", 2500, &ch, &position) == 0);
    REQUIRE(position == -1);
    REQUIRE(ch.rx_frequency == 145500000);
    REQUIRE(ch.tx_frequency == 145500000);
    REQUIRE(ch.mode == OPMODE_FM);
    REQUIRE(ch.power == 2500);

    REQUIRE(tuneTarget_find("433.4125 DMR", 0, &ch, &position) == 0);
    REQUIRE(ch.rx_frequency == 433412500);
    REQUIRE(ch.mode == OPMODE_DMR);
    REQUIRE(ch.dmr.dmr_timeslot == 1);
}

TEST_CASE("Tune targets: channels", "[emcom]")
{
    channel_t ch;
    int32_t position = 0;

    freshVolume();
    REQUIRE(tuneTarget_find("#3", 0, &ch, &position) == 0);
    REQUIRE(position == 2);
    REQUIRE(ch.tx_frequency == 145000000);

    REQUIRE(tuneTarget_find("local REPEATER", 0, &ch, &position) == 0);
    REQUIRE(position == 2);
    REQUIRE(ch.rx_frequency == 145600000);

    // The empty slot, one past the end, and names nobody has
    REQUIRE(tuneTarget_find("#2", 0, &ch, &position) == -ENOENT);
    REQUIRE(tuneTarget_find("#4", 0, &ch, &position) == -ENOENT);
    REQUIRE(tuneTarget_find("Local", 0, &ch, &position) == -ENOENT);
    REQUIRE(tuneTarget_find("145.500 net", 0, &ch, &position) == -ENOENT);

    REQUIRE(tuneTarget_check("#0") == -EINVAL);
    REQUIRE(tuneTarget_check("#1x") == -EINVAL);
    REQUIRE(tuneTarget_check("") == -EINVAL);
    REQUIRE(tuneTarget_check("12345678901234567890123456789012") == -EINVAL);
    REQUIRE(tuneTarget_check("2 m") == 0);
}

TEST_CASE("PACE plan file", "[emcom]")
{
    struct pacePlan plan;

    freshVolume();
    REQUIRE(pace_load(&plan) == -ENOENT);

    writeFile(PACE_FILE, "# our plan\r\n"
                         "P,Local repeater,\"On the hour, five minutes\"\r\n"
                         "emergency,145.500\n"
                         "a,#1,\n"
                         "\n"
                         "P,again,\n"
                         "X,145.500,\n"
                         "C,,nothing\n");
    REQUIRE(pace_load(&plan) == 0);
    REQUIRE(plan.skipped == 3);
    REQUIRE(std::string(plan.entry[PACE_PRIMARY].where) == "Local repeater");
    REQUIRE(std::string(plan.entry[PACE_PRIMARY].note)
            == "On the hour, five minutes");
    REQUIRE(std::string(plan.entry[PACE_ALTERNATE].where) == "#1");
    REQUIRE(plan.entry[PACE_CONTINGENCY].where[0] == '\0');
    REQUIRE(std::string(plan.entry[PACE_EMERGENCY].where) == "145.500");
    REQUIRE(plan.entry[PACE_EMERGENCY].note[0] == '\0');
    REQUIRE(std::string(pace_name(PACE_CONTINGENCY)) == "Contingency");
}

TEST_CASE("Schedule lines", "[emcom]")
{
    const struct scheduleEntry entry =
        parsed("19:05,daily,30,Local repeater,Evening net");
    REQUIRE(entry.start == (19 * 60) + 5);
    REQUIRE(entry.minutes == 30);
    REQUIRE(entry.days == SCHEDULE_DAILY);
    REQUIRE(std::string(entry.where) == "Local repeater");
    REQUIRE(std::string(entry.note) == "Evening net");

    REQUIRE(parsed("8:00,mon-fri,1").days == 0x1F);
    REQUIRE(parsed("8:00,Mon wed  sun,1").days == 0x45);
    REQUIRE(parsed("8:00,sat-mon,1").days == 0x61);
    REQUIRE(parsed("8:00,tue,1440").where[0] == '\0');

    REQUIRE(parseResult("# comment") == 1);
    REQUIRE(parseResult("") == 1);
    REQUIRE(parseResult("24:00,daily,30") == -EINVAL);
    REQUIRE(parseResult("10:60,daily,30") == -EINVAL);
    REQUIRE(parseResult("1000,daily,30") == -EINVAL);
    REQUIRE(parseResult("10:00,,30") == -EINVAL);
    REQUIRE(parseResult("10:00,monday,30") == -EINVAL);
    REQUIRE(parseResult("10:00,mon-,30") == -EINVAL);
    REQUIRE(parseResult("10:00,daily,0") == -EINVAL);
    REQUIRE(parseResult("10:00,daily,1441") == -EINVAL);
    REQUIRE(parseResult("10:00,daily") == -EINVAL);
    REQUIRE(parseResult("10:00,daily,5,#x") == -EINVAL);

    char days[SCHEDULE_DAYS_SIZE];
    schedule_formatDays(days, SCHEDULE_DAILY);
    REQUIRE(std::string(days) == "daily");
    schedule_formatDays(days, 0x45);
    REQUIRE(std::string(days) == "mon wed sun");
    schedule_formatDays(days, 0x7E);
    REQUIRE(std::string(days) == "tue wed thu fri sat sun");
}

TEST_CASE("Schedule: when a slot runs", "[emcom]")
{
    // 2026-12-31 is a Thursday
    const uint32_t thursday = at(26, 12, 31, 0, 0);
    const struct scheduleEntry net = parsed("19:00,thu,30");
    const uint32_t start = thursday + (19 * HOUR);

    REQUIRE(schedule_running(&net, start - 1) == 0);
    REQUIRE(schedule_running(&net, start) == start);
    REQUIRE(schedule_running(&net, start + (30 * MINUTE) - 1) == start);
    REQUIRE(schedule_running(&net, start + (30 * MINUTE)) == 0);
    REQUIRE(schedule_running(&net, start + DAY) == 0);
    REQUIRE(schedule_running(&net, start + (7 * DAY)) == start + (7 * DAY));

    // Past midnight into Friday, and the new year
    const struct scheduleEntry late = parsed("23:30,thu,60");
    const uint32_t lateStart = thursday + (23 * HOUR) + (30 * MINUTE);
    REQUIRE(schedule_running(&late, at(27, 1, 1, 0, 29)) == lateStart);
    REQUIRE(schedule_running(&late, at(27, 1, 1, 0, 30)) == 0);
    REQUIRE(schedule_running(&late, at(26, 12, 31, 0, 10)) == 0);
}

TEST_CASE("Schedule: slots found one after the other", "[emcom]")
{
    struct scheduleSlot slot;
    const uint32_t day = at(26, 12, 31, 0, 0);

    freshVolume();
    REQUIRE(schedule_look(day, 0, &slot) == -ENOENT);

    writeFile(SCHEDULE_FILE, "10:30,daily,60,#3,second\n"
                             "10:00,daily,60,#1,first\n"
                             "bad line\n"
                             "10:00,daily,5,,same time\n"
                             "15:00,fri,5,,not today\n");
    REQUIRE(schedule_look(day + (9 * HOUR), 0, &slot) == 0);

    const uint32_t ten = day + (10 * HOUR);
    REQUIRE(schedule_look(ten, 0, &slot) == 1);
    REQUIRE(slot.start == ten);
    REQUIRE(std::string(slot.entry.note) == "first");
    REQUIRE(slot.others == 1);
    REQUIRE(schedule_look(ten + MINUTE, slot.start, &slot) == 0);

    // The earliest first, then the one that overlaps it
    const uint32_t both = ten + (45 * MINUTE);
    REQUIRE(schedule_look(both, 0, &slot) == 1);
    REQUIRE(slot.start == ten);
    REQUIRE(slot.others == 0);
    REQUIRE(schedule_look(both, slot.start, &slot) == 1);
    REQUIRE(std::string(slot.entry.note) == "second");
    REQUIRE(schedule_look(both, slot.start, &slot) == 0);
    REQUIRE(schedule_look(day + (15 * HOUR), 0, &slot) == 0);

    auto list = std::make_unique<struct scheduleList>();
    REQUIRE(schedule_load(list.get()) == 0);
    REQUIRE(list->count == 4);
    REQUIRE(list->skipped == 1);
}

TEST_CASE("Net control: check-ins", "[emcom]")
{
    auto roll = std::make_unique<struct rollCall>();
    size_t index = 99;

    REQUIRE(roll_checkIn(roll.get(), "om0abc", 100, &index) == 0);
    REQUIRE(index == 0);
    REQUIRE(roll_checkIn(roll.get(), "2308094", 200, &index) == 0);
    REQUIRE(roll_checkIn(roll.get(), "OE/OM0ABC/P", 300, &index) == 0);
    REQUIRE(index == 2);
    REQUIRE(std::string(roll->entry[0].station) == "OM0ABC");

    // Again: the first time stays, one that left is back
    roll->entry[0].state = ROLL_LEFT;
    REQUIRE(roll_count(roll.get(), ROLL_LEFT) == 1);
    REQUIRE(roll_checkIn(roll.get(), "OM0ABC", 400, &index) == 1);
    REQUIRE(index == 0);
    REQUIRE(roll->entry[0].time == 100);
    REQUIRE(roll->entry[0].state == ROLL_IN);
    roll->entry[1].state = ROLL_PRIORITY;
    REQUIRE(roll_checkIn(roll.get(), "2308094", 400, &index) == 1);
    REQUIRE(roll->entry[1].state == ROLL_PRIORITY);

    REQUIRE(roll_checkIn(roll.get(), "", 0, &index) == -EINVAL);
    REQUIRE(roll_checkIn(roll.get(), "A,B", 0, &index) == -EINVAL);
    REQUIRE(roll_checkIn(roll.get(), "1234567890123", 0, &index) == -EINVAL);

    roll_remove(roll.get(), 1);
    REQUIRE(roll->count == 2);
    REQUIRE(std::string(roll->entry[1].station) == "OE/OM0ABC/P");

    for (int i = 0; roll->count < ROLL_MAX; i++)
        REQUIRE(roll_checkIn(roll.get(), std::to_string(i).c_str(), 0, &index)
                == 0);
    REQUIRE(roll_checkIn(roll.get(), "FULL", 0, &index) == -ENOSPC);
}

TEST_CASE("Net control: stations that went quiet", "[emcom]")
{
    auto roll = std::make_unique<struct rollCall>();
    const uint32_t start = 1000000;
    size_t index;

    REQUIRE(roll_checkIn(roll.get(), "OM0ABC", start, &index) == 0);
    REQUIRE(roll_checkIn(roll.get(), "OM0DEF", start, &index) == 0);
    REQUIRE(roll_checkIn(roll.get(), "OM0GHI", 0, &index) == 0);
    REQUIRE(roll_checkIn(roll.get(), "OM0JKL", start, &index) == 0);
    roll->entry[3].state = ROLL_LEFT;

    // One is heard; neither a stranger nor an older over counts
    REQUIRE(roll_heard(roll.get(), "om0def", start + 600));
    REQUIRE_FALSE(roll_heard(roll.get(), "OM0DEF", start + 600));
    REQUIRE_FALSE(roll_heard(roll.get(), "OM0DEF", start + 500));
    REQUIRE_FALSE(roll_heard(roll.get(), "OM0XYZ", start + 600));

    const uint32_t now = start + 900;
    REQUIRE(roll_quietMinutes(&roll->entry[0], now) == 15);
    REQUIRE(roll_quietMinutes(&roll->entry[1], now) == 5);
    REQUIRE(roll_quietMinutes(&roll->entry[2], now) == 0);
    REQUIRE(roll_quietMinutes(&roll->entry[3], now) == 0);
    REQUIRE(roll_quietMinutes(&roll->entry[0], 0) == 0);
    REQUIRE(roll_quietMinutes(&roll->entry[0], start - 60) == 0);

    REQUIRE(roll_countQuiet(roll.get(), now, 15) == 1);
    REQUIRE(roll_countQuiet(roll.get(), now, 5) == 2);
    REQUIRE(roll_countQuiet(roll.get(), now, 0) == 0);
    REQUIRE(roll_nextQuiet(roll.get(), 1, now, 5) == 1);
    REQUIRE(roll_nextQuiet(roll.get(), 2, now, 5) == 0);
    REQUIRE(roll_nextQuiet(roll.get(), 0, now, 16) == -ENOENT);
    REQUIRE(roll_nextQuiet(roll.get(), 0, now, 0) == -ENOENT);

    // A check-in again is heard too
    REQUIRE(roll_checkIn(roll.get(), "OM0ABC", now, &index) == 1);
    REQUIRE(roll_countQuiet(roll.get(), now, 15) == 0);

    REQUIRE(roll_quietLimit(ROLL_QUIET_OFF) == 0);
    REQUIRE(roll_quietLimit(ROLL_QUIET_30M) == 30);
    REQUIRE(roll_quietLimit(ROLL_QUIET_NUM) == 0);
}

TEST_CASE("Net control: the file", "[emcom]")
{
    auto roll = std::make_unique<struct rollCall>();
    auto again = std::make_unique<struct rollCall>();
    char path[ROLL_PATH_SIZE];
    size_t index;

    freshVolume();
    REQUIRE(roll_load(roll.get()) == 0);
    REQUIRE(roll->count == 0);

    const uint32_t start = at(26, 12, 31, 19, 2) + 11;
    REQUIRE(roll_checkIn(roll.get(), "OM0ABC", start, &index) == 0);
    REQUIRE(roll_checkIn(roll.get(), "2308094", 0, &index) == 0);
    roll->entry[0].state = ROLL_TRAFFIC;
    REQUIRE(roll_heard(roll.get(), "2308094", start + 1200));
    REQUIRE(roll_save(roll.get()) == 0);
    REQUIRE(readFile(ROLL_FILE)
            == "number,station,state,time_utc,heard_utc\n"
               "1,OM0ABC,traffic,2026-12-31 19:02:11,2026-12-31 19:02:11\n"
               "2,2308094,in,,2026-12-31 19:22:11\n");

    REQUIRE(roll_load(again.get()) == 0);
    REQUIRE(again->count == 2);
    REQUIRE(again->skipped == 0);
    REQUIRE(again->entry[0].time == start);
    REQUIRE(again->entry[0].state == ROLL_TRAFFIC);
    REQUIRE(again->entry[0].heard == start);
    REQUIRE(again->entry[1].time == 0);
    REQUIRE(again->entry[1].heard == start + 1200);

    // A new net leaves the old one under its time, never over another
    REQUIRE(roll_close(roll.get(), path) == 0);
    REQUIRE(std::string(path) == "/nets/20261231-1902.csv");
    REQUIRE(roll->count == 0);
    REQUIRE(roll_save(again.get()) == 0);
    REQUIRE(roll_close(again.get(), path) == 0);
    REQUIRE(std::string(path) == "/nets/20261231-1902-2.csv");
    REQUIRE(roll_close(again.get(), path) == -ENOENT);

    writeFile(ROLL_FILE, "number,station,state,time_utc\n"
                         "1,OM0ABC,asleep,\n"
                         "2,OM0ABC,left,2026-13-31 19:02:11\n"
                         "3,OM0ABC,in,\n");
    REQUIRE(roll_load(again.get()) == 0);
    REQUIRE(again->count == 1);
    REQUIRE(again->entry[0].state == ROLL_IN);
    REQUIRE(again->entry[0].time == 0);
    REQUIRE(again->skipped == 1);
}

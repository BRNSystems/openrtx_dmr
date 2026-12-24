/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "core/eventlog.h"
#include "core/fs.h"
#include "interfaces/nvmem.h"

/*
 * The event log on the Linux flash file system, in a fresh directory, with
 * the default 16384-byte file limit (512 records).
 */
static constexpr size_t FILE_RECORDS = 16384 / sizeof(struct eventRecord);

static void freshLog()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/eventlog_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    eventlog_terminate();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(eventlog_init() == 0);
    eventlog_setEnabled(true);
}

static struct eventRecord record(const uint32_t n, const char *src = "",
                                 const uint8_t kind = EVENT_RX,
                                 const uint8_t mode = 3)
{
    struct eventRecord rec;

    memset(&rec, 0, sizeof(rec));
    rec.frequency = n;
    rec.kind = kind;
    rec.mode = mode;
    strncpy(rec.src, src, sizeof(rec.src));
    return rec;
}

static void appendFlushed(const uint32_t first, const uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        struct eventRecord rec = record(first + i);
        eventlog_append(&rec);
        if (((i + 1) % EVENTLOG_QUEUE) == 0)
            REQUIRE(eventlog_flush() == 0);
    }
    REQUIRE(eventlog_flush() == 0);
}

TEST_CASE("Event log: append, flush, read newest first", "[eventlog]")
{
    freshLog();
    struct eventRecord recs[4];

    for (uint32_t i = 1; i <= 3; i++) {
        struct eventRecord rec = record(i);
        eventlog_append(&rec);
    }
    REQUIRE(eventlog_count() == 3);
    REQUIRE(eventlog_read(0, recs, 4) == 3);
    REQUIRE(recs[0].frequency == 3);
    REQUIRE(recs[2].frequency == 1);

    REQUIRE(eventlog_flush() == 0);
    struct eventRecord rec = record(4);
    eventlog_append(&rec);

    // One queued, three in the file
    REQUIRE(eventlog_count() == 4);
    REQUIRE(eventlog_read(0, recs, 4) == 4);
    REQUIRE(recs[0].frequency == 4);
    REQUIRE(recs[1].frequency == 3);
    REQUIRE(recs[3].frequency == 1);
    REQUIRE(eventlog_read(2, recs, 4) == 2);
    REQUIRE(recs[0].frequency == 2);
    REQUIRE(eventlog_read(4, recs, 4) == 0);

    REQUIRE(eventlog_appended() == 4);
    REQUIRE(eventlog_latest(&rec));
    REQUIRE(rec.frequency == 4);
}

TEST_CASE("Event log: a full queue drops, no volume keeps", "[eventlog]")
{
    freshLog();
    REQUIRE(fs_unmount() == 0);

    for (uint32_t i = 0; i < EVENTLOG_QUEUE + 2; i++) {
        struct eventRecord rec = record(i);
        eventlog_append(&rec);
    }
    REQUIRE(eventlog_dropped() == 2);
    REQUIRE(eventlog_flush() == -ENODEV);
    REQUIRE(eventlog_count() == EVENTLOG_QUEUE);

    REQUIRE(fs_mount() == 0);
    REQUIRE(eventlog_flush() == 0);
    REQUIRE(eventlog_count() == EVENTLOG_QUEUE);

    struct eventRecord rec;
    REQUIRE(eventlog_read(0, &rec, 1) == 1);
    REQUIRE(rec.frequency == EVENTLOG_QUEUE - 1);
}

TEST_CASE("Event log: switched off records nothing", "[eventlog]")
{
    freshLog();
    eventlog_setEnabled(false);
    struct eventRecord rec = record(1);
    eventlog_append(&rec);
    REQUIRE(eventlog_count() == 0);
    REQUIRE(eventlog_appended() == 0);
}

TEST_CASE("Event log: the ring wraps over two files", "[eventlog]")
{
    freshLog();
    appendFlushed(0, FILE_RECORDS + 40);

    struct fsInfo info;
    REQUIRE(fs_stat(EVENTLOG_PATH_OLD, &info) == 0);
    REQUIRE(fs_stat(EVENTLOG_PATH, &info) == 0);
    REQUIRE(info.size < 16384);

    size_t total = eventlog_count();
    REQUIRE(total == FILE_RECORDS + 40);

    // Newest first across the two files, none lost at the seam
    struct eventRecord recs[8];
    for (size_t index = 0; index < total; index += 8) {
        size_t got = eventlog_read(index, recs, 8);
        for (size_t i = 0; i < got; i++)
            REQUIRE(recs[i].frequency == total - 1 - (index + i));
    }

    // A second wrap drops the oldest file
    appendFlushed(FILE_RECORDS + 40, FILE_RECORDS);
    REQUIRE(eventlog_count() < 2 * FILE_RECORDS);
    struct eventRecord newest;
    REQUIRE(eventlog_read(0, &newest, 1) == 1);
    REQUIRE(newest.frequency == 2 * FILE_RECORDS + 39);
}

TEST_CASE("Event log: a record cut short is not read", "[eventlog]")
{
    freshLog();
    appendFlushed(10, 2);

    // As if the power was cut in the middle of a record
    struct fsFile *f;
    REQUIRE(fs_open(&f, EVENTLOG_PATH, FS_O_WRITE | FS_O_APPEND) == 0);
    uint8_t half[16] = { 0xAA };
    REQUIRE(fs_write(f, half, sizeof(half)) == (int)sizeof(half));
    REQUIRE(fs_close(f) == 0);

    struct eventRecord recs[4];
    REQUIRE(eventlog_count() == 2);
    REQUIRE(eventlog_read(0, recs, 4) == 2);
    REQUIRE(recs[0].frequency == 11);
    REQUIRE(recs[1].frequency == 10);
}

TEST_CASE("Event log: clear", "[eventlog]")
{
    freshLog();
    appendFlushed(0, 20);
    struct eventRecord rec = record(99);
    eventlog_append(&rec);

    REQUIRE(eventlog_clear() == 0);
    REQUIRE(eventlog_count() == 0);
    REQUIRE(eventlog_read(0, &rec, 1) == 0);
}

TEST_CASE("Event log: last heard, one per source and mode", "[eventlog]")
{
    freshLog();
    const struct eventRecord recs[] = {
        record(1, "OM1AAA"),           record(2, "OM1BBB"),
        record(3, "OM1AAA"),           record(4, "", EVENT_RX),
        record(5, "OM1CCC", EVENT_TX), record(6, "OM1AAA", EVENT_RX, 2),
        record(7, "OM1BBB"),
    };
    for (const auto &r : recs)
        eventlog_append(&r);
    REQUIRE(eventlog_flush() == 0);

    struct eventRecord heard[EVENTLOG_HEARD_MAX];
    size_t n = eventlog_lastHeard(heard, EVENTLOG_HEARD_MAX);
    REQUIRE(n == 3);
    REQUIRE(heard[0].frequency == 7); // OM1BBB, M17
    REQUIRE(heard[1].frequency == 6); // OM1AAA, DMR
    REQUIRE(heard[2].frequency == 3); // OM1AAA, M17, the newer one

    REQUIRE(eventlog_lastHeard(heard, 1) == 1);
}

TEST_CASE("Event log: time packing", "[eventlog]")
{
    datetime_t t = {};
    t.year = 26;
    t.month = 12;
    t.date = 24;
    t.hour = 21;
    t.minute = 59;
    t.second = 58;

    uint32_t packed = eventlog_packTime(&t);
    REQUIRE((packed >> 26) == 26);
    REQUIRE(((packed >> 22) & 0x0F) == 12);
    REQUIRE(((packed >> 17) & 0x1F) == 24);
    REQUIRE(((packed >> 12) & 0x1F) == 21);
    REQUIRE(((packed >> 6) & 0x3F) == 59);
    REQUIRE((packed & 0x3F) == 58);
}

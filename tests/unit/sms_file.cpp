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
#include <string>

#include "core/fs.h"
#include "drivers/NVM/posix_file.h"
#include "interfaces/nvmem.h"
#include "protocols/data/sms_history_file.h"

/*
 * The inbox files on the Linux NVM table: the volume on the emulated
 * external flash, in a fresh directory.
 */
static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/sms_file_test_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    opened = true;
}

static void freshVolume()
{
    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static struct sms_history_entry makeEntry(const uint32_t number)
{
    struct sms_history_entry entry = {};

    entry.source = number + 100U;
    entry.destination = 42U;
    entry.transport = SMS_TRANSPORT_M17;
    entry.text_length = 5U;
    memcpy(entry.text, "msg", 3);
    entry.text[3] = (char)('0' + ((number / 10U) % 10U));
    entry.text[4] = (char)('0' + (number % 10U));
    return entry;
}

static void append(struct sms_history_store *store, const uint32_t count,
                   const uint32_t first = 0)
{
    for (uint32_t i = first; i < (first + count); i++) {
        const struct sms_history_entry entry = makeEntry(i);
        REQUIRE(sms_history_append(store, &entry) == 0);
    }
}

static uint32_t stored(struct sms_history_store *store)
{
    struct sms_history_span span;

    REQUIRE(sms_history_span(store, &span) == 0);
    return span.count;
}

static bool exists(const char *path)
{
    struct fsInfo info;

    return fs_stat(path, &info) == 0;
}

TEST_CASE("SMS inbox file: messages kept across a remount", "[sms][fs]")
{
    freshVolume();

    struct sms_history_store store;
    REQUIRE(sms_history_file_init(&store) == 0);
    REQUIRE(stored(&store) == 0);

    // An empty inbox takes no files
    REQUIRE_FALSE(exists(SMS_HISTORY_FILE_DIR));

    // Over two sectors
    append(&store, SMS_HISTORY_RECORDS_PER_SECTOR + 4);
    REQUIRE(exists("/sms/inbox/00"));
    REQUIRE(exists("/sms/inbox/01"));
    REQUIRE_FALSE(exists("/sms/inbox/01.tmp"));

    struct fsInfo info;
    REQUIRE(fs_stat("/sms/inbox/01", &info) == 0);
    REQUIRE(info.size == 4 * SMS_HISTORY_RECORD_SIZE);
    sms_history_file_terminate(&store);

    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
    REQUIRE(sms_history_file_init(&store) == 0);
    REQUIRE(stored(&store) == SMS_HISTORY_RECORDS_PER_SECTOR + 4);

    struct sms_history_entry recent[3];
    size_t count = 0;
    REQUIRE(sms_history_read_recent(&store, recent, 3, &count) == 0);
    REQUIRE(count == 3);
    REQUIRE(recent[0].source == SMS_HISTORY_RECORDS_PER_SECTOR + 3 + 100);
    REQUIRE(std::string(recent[0].text) == "msg39");
    sms_history_file_terminate(&store);
}

TEST_CASE("SMS inbox file: the copy is dropped when the volume changes",
          "[sms][fs]")
{
    freshVolume();

    struct sms_history_store store;
    REQUIRE(sms_history_file_init(&store) == 0);
    append(&store, 3);
    REQUIRE(stored(&store) == 3);

    // Formatted from the PC: the inbox is gone, not served from RAM
    REQUIRE(fs_format() == 0);
    REQUIRE(stored(&store) == 0);
    append(&store, 1, 10);
    REQUIRE(stored(&store) == 1);

    // Unmounted: the inbox answers with an error
    REQUIRE(fs_unmount() == 0);
    struct sms_history_span span;
    REQUIRE(sms_history_span(&store, &span) == -ENODEV);
    const struct sms_history_entry entry = makeEntry(20);
    REQUIRE(sms_history_append(&store, &entry) == -ENODEV);
    REQUIRE(fs_mount() == 0);
    REQUIRE(stored(&store) == 1);
    sms_history_file_terminate(&store);
}

TEST_CASE("SMS inbox file: the ring wraps over all sectors", "[sms][fs]")
{
    freshVolume();

    struct sms_history_store store;
    REQUIRE(sms_history_file_init(&store) == 0);
    append(&store, SMS_HISTORY_CAPACITY + 2);
    REQUIRE(stored(&store)
            == SMS_HISTORY_CAPACITY - SMS_HISTORY_RECORDS_PER_SECTOR + 2);

    // Sector 0 was erased (its file removed) and written again
    struct fsInfo info;
    REQUIRE(fs_stat("/sms/inbox/00", &info) == 0);
    REQUIRE(info.size == 2 * SMS_HISTORY_RECORD_SIZE);

    struct sms_history_entry recent[1];
    size_t count = 0;
    REQUIRE(sms_history_read_recent(&store, recent, 1, &count) == 0);
    REQUIRE(recent[0].sequence == SMS_HISTORY_CAPACITY + 1);
    sms_history_file_terminate(&store);
}

TEST_CASE("SMS inbox file: an append survives power cuts", "[sms][fs]")
{
    freshVolume();

    struct sms_history_store store;
    REQUIRE(sms_history_file_init(&store) == 0);

    // The next append starts a new sector, the one after fills one in place
    const uint32_t before = SMS_HISTORY_RECORDS_PER_SECTOR;
    append(&store, before);

    for (uint32_t extra = 0; extra < 2; extra++) {
        bool completed = false;
        for (long ops = 0; !completed; ops++) {
            const struct sms_history_entry entry = makeEntry(500 + extra);
            posixFlash_cutAfter(ops);
            const int ret = sms_history_append(&store, &entry);
            completed = !posixFlash_cutHappened();
            posixFlash_cutAfter(-1);
            REQUIRE(((ret == 0) || !completed));

            // Restart
            sms_history_file_terminate(&store);
            REQUIRE(fs_unmount() == 0);
            REQUIRE(fs_mount() == 0);
            REQUIRE(sms_history_file_init(&store) == 0);

            const uint32_t count = stored(&store);
            REQUIRE(((count == (before + extra))
                     || (count == (before + extra + 1))));
            if (completed)
                REQUIRE(count == (before + extra + 1));

            // The new message, if there, is whole; the old ones are all there
            struct sms_history_entry recent[2];
            size_t read = 0;
            REQUIRE(sms_history_read_recent(&store, recent, 2, &read) == 0);
            if (count == (before + extra + 1)) {
                REQUIRE(recent[0].source == 600 + extra);
                if (!completed)
                    completed = true;
            } else {
                REQUIRE(recent[0].sequence == before + extra - 1);
            }
            REQUIRE(ops < 1000);
        }
    }
    sms_history_file_terminate(&store);
}

TEST_CASE("SMS inbox file: sent flag and time kept, clear empties it",
          "[sms][fs]")
{
    freshVolume();

    struct sms_history_store store;
    REQUIRE(sms_history_file_init(&store) == 0);
    struct sms_history_entry entry = makeEntry(7);
    entry.flags = SMS_HISTORY_SENT;
    entry.minutes = sms_history_minutes(2026, 12, 25, 19, 45);
    REQUIRE(sms_history_append(&store, &entry) == 0);
    append(&store, 1, 8);

    struct sms_history_entry recent[2];
    size_t count = 0;
    REQUIRE(sms_history_read_recent(&store, recent, 2, &count) == 0);
    REQUIRE(count == 2);
    REQUIRE(recent[0].flags == 0U);
    REQUIRE(recent[0].minutes == 0U);
    REQUIRE(recent[1].flags == SMS_HISTORY_SENT);
    REQUIRE(recent[1].minutes == entry.minutes);

    REQUIRE(sms_history_clear(&store) == 0);
    REQUIRE(stored(&store) == 0);
    append(&store, 2);
    REQUIRE(stored(&store) == 2);
    sms_history_file_terminate(&store);
}

TEST_CASE("SMS message time: minutes and back", "[sms]")
{
    REQUIRE(sms_history_minutes(2020, 1, 1, 0, 0) == 0U);
    REQUIRE(sms_history_minutes(2020, 1, 1, 0, 1) == 1U);
    REQUIRE(sms_history_minutes(2020, 3, 1, 0, 0) == (31U + 29U) * 1440U);
    REQUIRE(sms_history_minutes(2019, 12, 31, 23, 59) == 0U);
    REQUIRE(sms_history_minutes(2060, 1, 1, 0, 0) == 0U);

    const uint32_t minutes = sms_history_minutes(2028, 2, 29, 23, 58);
    uint16_t year;
    uint8_t month, day, hour, minute;
    sms_history_date(minutes, &year, &month, &day, &hour, &minute);
    REQUIRE(year == 2028);
    REQUIRE(month == 2);
    REQUIRE(day == 29);
    REQUIRE(hour == 23);
    REQUIRE(minute == 58);
}

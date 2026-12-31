/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "core/fs.h"
#include "core/missed_calls.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"

static constexpr uint32_t OWN_ID = 2300001;
static constexpr uint32_t TIME = 850000000;

static const struct missedOwner OWNER = {
    OWN_ID,
    "OK1TST",
};

static struct eventRecord over(const uint8_t kind, const uint8_t mode,
                               const char *src, const char *dst,
                               const uint16_t duration, const uint8_t info = 0)
{
    struct eventRecord rec = {};

    rec.kind = kind;
    rec.mode = mode;
    rec.duration = duration;
    rec.info = info;
    std::strncpy(rec.src, src, sizeof(rec.src));
    std::strncpy(rec.dst, dst, sizeof(rec.dst));
    return rec;
}

static struct eventRecord call(const char *src, const uint16_t duration = 30)
{
    return over(EVENT_RX, OPMODE_DMR, src, "2300001", duration,
                EVENTLOG_INFO_PRIVATE | 1);
}

static struct eventRecord answer(const uint16_t duration = 30,
                                 const uint8_t mode = OPMODE_DMR)
{
    return over(EVENT_TX, mode, "2300001", "2300002", duration);
}

TEST_CASE("Calls to this radio alone", "[missed]")
{
    const auto toUs = [](const struct eventRecord &rec) {
        return missedCalls_isToUs(&rec, &OWNER);
    };

    REQUIRE(toUs(call("2300002")));
    // A group of the same number, another radio, nobody known
    REQUIRE_FALSE(toUs(over(EVENT_RX, OPMODE_DMR, "2300002", "2300001", 30)));
    REQUIRE_FALSE(toUs(over(EVENT_RX, OPMODE_DMR, "2300002", "2300003", 30,
                            EVENTLOG_INFO_PRIVATE)));
    REQUIRE_FALSE(toUs(call("")));

    REQUIRE(toUs(over(EVENT_RX, OPMODE_M17, "OK2ABC", "OK1TST", 30)));
    REQUIRE_FALSE(toUs(over(EVENT_RX, OPMODE_M17, "OK2ABC", "ALL", 30)));
    REQUIRE_FALSE(toUs(over(EVENT_RX, OPMODE_FM, "", "", 30)));
    REQUIRE_FALSE(toUs(answer()));

    const struct missedOwner nobody = { 0, "" };
    const struct eventRecord zero = over(EVENT_RX, OPMODE_DMR, "1", "0", 30,
                                         EVENTLOG_INFO_PRIVATE);
    const struct eventRecord empty = over(EVENT_RX, OPMODE_M17, "OK2ABC", "",
                                          30);
    REQUIRE_FALSE(missedCalls_isToUs(&zero, &nobody));
    REQUIRE_FALSE(missedCalls_isToUs(&empty, &nobody));
}

TEST_CASE("A call nobody answers", "[missed]")
{
    struct missedTracker tracker = {};
    struct missedCall missed = {};
    const auto take = [&](const struct eventRecord &rec, const long long now,
                          const char *file = "") {
        return missedCalls_over(&tracker, &rec, &OWNER, now, TIME, file,
                                &missed);
    };

    SECTION("is missed after the time to answer")
    {
        REQUIRE_FALSE(take(call("2300002", 55), 100000, "a.amb"));
        REQUIRE_FALSE(missedCalls_due(&tracker, 159999, &missed));
        REQUIRE(missedCalls_due(&tracker, 160000, &missed));
        REQUIRE(std::string(missed.from) == "2300002");
        REQUIRE(std::string(missed.recording) == "a.amb");
        REQUIRE(missed.time == TIME - 5);
        REQUIRE(missed.duration == 55);
        REQUIRE(missed.overs == 1);
        REQUIRE(missed.seen == 0);
        REQUIRE_FALSE(missedCalls_due(&tracker, 900000, &missed));
    }

    SECTION("is one call with all its overs, the longest recording kept")
    {
        take(call("2300002", 20), 100000, "a.amb");
        take(call("2300002", 90), 140000, "b.amb");
        take(call("2300002", 10), 180000, "c.amb");
        REQUIRE_FALSE(missedCalls_due(&tracker, 200000, &missed));
        REQUIRE(missedCalls_due(&tracker, 240000, &missed));
        REQUIRE(missed.overs == 3);
        REQUIRE(missed.duration == 90);
        REQUIRE(std::string(missed.recording) == "b.amb");
    }

    SECTION("is missed at once when somebody else calls")
    {
        take(call("2300002"), 100000);
        REQUIRE(take(call("2300003"), 110000));
        REQUIRE(std::string(missed.from) == "2300002");
        REQUIRE(missedCalls_due(&tracker, 170000, &missed));
        REQUIRE(std::string(missed.from) == "2300003");
    }

    SECTION("is not one that was answered")
    {
        take(call("2300002"), 100000);
        take(answer(), 110000);
        REQUIRE_FALSE(missedCalls_due(&tracker, 900000, &missed));

        // The last words of the conversation are not a new call
        take(call("2300002"), 120000);
        REQUIRE_FALSE(missedCalls_due(&tracker, 900000, &missed));

        // A minute later it is one
        take(call("2300002"), 180000);
        REQUIRE(missedCalls_due(&tracker, 900000, &missed));
    }

    SECTION("is not answered by an acknowledgement or in another mode")
    {
        take(call("2300002"), 100000);
        take(answer(9), 102000);
        take(answer(30, OPMODE_FM), 104000);
        REQUIRE(missedCalls_due(&tracker, 900000, &missed));
    }
}

static void freshVolume()
{
    char dir[] = "/tmp/missed_calls_test_XXXXXX";

    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void makeRecording(const char *path, const uint8_t flags)
{
    struct recHeader header = {};
    uint8_t buf[REC_HEADER_MAX];
    struct fsFile *file = nullptr;

    header.format = REC_FORMAT_AMBE;
    header.mode = OPMODE_DMR;
    header.flags = flags;
    const size_t size = recFile_writeHeader(&header, buf);
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, buf, size) == (int)size);
    REQUIRE(fs_close(file) == 0);
}

TEST_CASE("The list of missed calls", "[missed]")
{
    freshVolume();
    REQUIRE(fs_mkdir(REC_DIR) == 0);
    makeRecording(REC_DIR "/own.amb", REC_FLAG_RX | REC_FLAG_OWN);
    makeRecording(REC_DIR "/group.amb", REC_FLAG_RX);

    const auto list = std::make_unique<struct missedList>();
    REQUIRE(missedCalls_load(list.get()) == 0);
    REQUIRE(list->count == 0);

    struct missedCall missed = {};
    std::strcpy(missed.from, "1");
    std::strcpy(missed.recording, "own.amb");
    REQUIRE(missedCalls_add(&missed) == 1);
    std::strcpy(missed.from, "2");
    std::strcpy(missed.recording, "group.amb");
    REQUIRE(missedCalls_add(&missed) == 2);
    std::strcpy(missed.from, "3");
    std::strcpy(missed.recording, "gone.amb");
    REQUIRE(missedCalls_add(&missed) == 3);

    // Newest first; only the recording of a call to us is named
    REQUIRE(missedCalls_load(list.get()) == 0);
    REQUIRE(list->count == 3);
    REQUIRE(std::string(list->call[0].from) == "3");
    REQUIRE(list->call[0].recording[0] == '\0');
    REQUIRE(list->call[1].recording[0] == '\0');
    REQUIRE(std::string(list->call[2].recording) == "own.amb");

    for (size_t i = 0; i < list->count; i++)
        list->call[i].seen = 1;
    REQUIRE(missedCalls_save(list.get()) == 0);
    for (size_t i = 0; i < MISSED_MAX; i++)
        REQUIRE(missedCalls_add(&missed) == (int)i + 1);
    REQUIRE(missedCalls_load(list.get()) == 0);
    REQUIRE(list->count == MISSED_MAX);
}

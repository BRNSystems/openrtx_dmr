/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>

#include "core/scan.h"
#include "core/scan_skip.h"
#include "core/state.h"
#include "rtx/rtx.h"

static constexpr uint32_t TICK_MS = 25; // UI thread period
static constexpr uint16_t GUARD_MS = 90;
static constexpr uint16_t LISTEN_MS = 60;
static constexpr uint16_t HANG_MS = 2000;
static constexpr uint16_t DWELL_MS = 5000;

/*
 * A list of entries, some skipped, and a fake receiver: the entries that
 * carry a signal.
 */
struct fakeList {
    uint32_t skipMask;
    uint32_t signalMask;
};

static bool fakeSkip(void *ctx, uint32_t pos)
{
    const fakeList *list = static_cast<const fakeList *>(ctx);
    return (list->skipMask & (1u << pos)) != 0;
}

static uint16_t fakeListen(void *ctx, uint32_t pos)
{
    (void)ctx;
    (void)pos;
    return LISTEN_MS;
}

static constexpr scan_ops FAKE_OPS = {
    fakeSkip,
    fakeListen,
};

static scan_config makeConfig(const uint8_t resume)
{
    scan_config cfg;
    cfg.guardMs = GUARD_MS;
    cfg.hangMs = HANG_MS;
    cfg.dwellMs = DWELL_MS;
    cfg.resume = resume;
    return cfg;
}

/*
 * Run the scan with the fake receiver until the given time, as the UI does,
 * tuning whatever the engine asks. Returns the last action.
 */
static scanAction runUntil(scan *s, const fakeList &list, uint32_t &now,
                           const uint32_t end)
{
    scanAction action = SCAN_STAY;

    while ((now < end) && (action != SCAN_END)) {
        now += TICK_MS;
        const bool heard = (list.signalMask & (1u << scan_position(s))) != 0;
        action = scan_tick(s, now, heard);
    }

    return action;
}

TEST_CASE("Scan start", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    SECTION("empty list or home out of the list")
    {
        REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 0, 0, 0) == -EINVAL);
        REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 4, 0) == -EINVAL);
    }

    SECTION("every entry skipped")
    {
        list.skipMask = 0xF;
        REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, 0) == -ENOENT);
        REQUIRE(scan_running(&s) == false);
    }

    SECTION("first entry is the one after home")
    {
        REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 2, 0) == 0);
        REQUIRE(scan_running(&s));
        REQUIRE(scan_stopped(&s) == false);
        REQUIRE(scan_position(&s) == 3);
        REQUIRE(scan_home(&s) == 2);
    }
}

TEST_CASE("Scan steps, wraps and skips", "[scan]")
{
    scan s;
    fakeList list = { 1u << 2, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    REQUIRE(scan_position(&s) == 1);

    // Nothing before guard + listen time
    REQUIRE(runUntil(&s, list, now, GUARD_MS + LISTEN_MS - TICK_MS)
            == SCAN_STAY);
    REQUIRE(scan_position(&s) == 1);

    // Then 1 -> 3 (2 skipped) -> 0 -> 1
    const uint32_t expected[] = { 3, 0, 1 };
    for (const uint32_t pos : expected) {
        scanAction action = SCAN_STAY;
        while (action == SCAN_STAY) {
            now += TICK_MS;
            action = scan_tick(&s, now, false);
        }
        REQUIRE(action == SCAN_TUNE);
        REQUIRE(scan_position(&s) == pos);
    }
}

TEST_CASE("Scan ignores activity during the guard time", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, 0) == 0);
    REQUIRE(scan_tick(&s, GUARD_MS - 1, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s) == false);
    REQUIRE(scan_tick(&s, GUARD_MS, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s));
}

TEST_CASE("Scan stops on a signal and resumes after the hang time", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 2 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    runUntil(&s, list, now, 1000);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 2);

    // Signal for a long time: stays
    runUntil(&s, list, now, now + 10000);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 2);

    // Signal drops: stays for the hang time, then moves on
    list.signalMask = 0;
    const uint32_t dropped = now;
    runUntil(&s, list, now, dropped + HANG_MS - TICK_MS);
    REQUIRE(scan_stopped(&s));

    REQUIRE(runUntil(&s, list, now, dropped + HANG_MS) == SCAN_TUNE);
    REQUIRE(scan_stopped(&s) == false);
    REQUIRE(scan_position(&s) == 3);
}

TEST_CASE("Scan hang time restarts when the signal comes back", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, 0) == 0);
    REQUIRE(scan_tick(&s, 100, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_tick(&s, 1500, false) == SCAN_STAY);
    REQUIRE(scan_tick(&s, 1600, true) == SCAN_STAY);
    REQUIRE(scan_tick(&s, 3599, false) == SCAN_STAY);
    REQUIRE(scan_tick(&s, 3600, false) == SCAN_TUNE);
}

TEST_CASE("Scan dwell resumes with the signal still there", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 1 };
    const scan_config cfg = makeConfig(SCAN_RESUME_DWELL);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 3, 0, now) == 0);
    runUntil(&s, list, now, GUARD_MS);
    REQUIRE(scan_stopped(&s));
    const uint32_t stop = now;

    runUntil(&s, list, now, stop + DWELL_MS - TICK_MS);
    REQUIRE(scan_stopped(&s));
    REQUIRE(runUntil(&s, list, now, stop + DWELL_MS) == SCAN_TUNE);
    REQUIRE(scan_position(&s) == 2);
}

TEST_CASE("Scan resume never ends on the signal", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 3 };
    const scan_config cfg = makeConfig(SCAN_RESUME_NEVER);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 5, 0, now) == 0);
    REQUIRE(runUntil(&s, list, now, 10000) == SCAN_END);
    REQUIRE(scan_running(&s) == false);
    REQUIRE(scan_position(&s) == 3);
}

TEST_CASE("Scan nuisance delete", "[scan]")
{
    scan s;
    fakeList list = { 0, (1u << 1) | (1u << 2) };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 3, 0, now) == 0);
    runUntil(&s, list, now, 500);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 1);

    // Delete 1: on to 2, which also has a signal
    REQUIRE(scan_delete(&s) == 0);
    REQUIRE(scan_next(&s, now) == SCAN_TUNE);
    REQUIRE(scan_position(&s) == 2);
    runUntil(&s, list, now, now + 500);
    REQUIRE(scan_stopped(&s));

    // Delete 2: only 0 is left, and 1 is never visited again
    REQUIRE(scan_delete(&s) == 0);
    REQUIRE(scan_next(&s, now) == SCAN_TUNE);
    REQUIRE(scan_position(&s) == 0);
    for (int i = 0; i < 20; i++) {
        runUntil(&s, list, now, now + 200);
        REQUIRE(scan_position(&s) == 0);
    }

    // Delete the last one: the scan ends
    REQUIRE(scan_delete(&s) == 0);
    REQUIRE(scan_next(&s, now) == SCAN_END);
    REQUIRE(scan_running(&s) == false);
}

TEST_CASE("Scan nuisance delete is bounded", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 32, 0, 0) == 0);
    for (int i = 0; i < SCAN_MAX_DELETED; i++) {
        REQUIRE(scan_delete(&s) == 0);
        // Deleting the same entry twice takes no room
        REQUIRE(scan_delete(&s) == 0);
        REQUIRE(scan_next(&s, 0) == SCAN_TUNE);
    }
    REQUIRE(scan_delete(&s) == -ENOSPC);
    REQUIRE(scan_deletedCount(&s) == SCAN_MAX_DELETED);
}

TEST_CASE("Scan with one entry stays on it", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 1, 0, now) == 0);
    REQUIRE(scan_position(&s) == 0);
    REQUIRE(runUntil(&s, list, now, 1000) == SCAN_STAY);
    REQUIRE(scan_running(&s));

    list.signalMask = 1;
    runUntil(&s, list, now, 2000);
    REQUIRE(scan_stopped(&s));
}

TEST_CASE("Scan goto picks the next entry", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 2, 0, 0) == 0);
    REQUIRE(scan_position(&s) == 1);
    scan_goto(&s, 0, 100);
    REQUIRE(scan_position(&s) == 0);
    REQUIRE(scan_tick(&s, 100 + GUARD_MS, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s));
}

TEST_CASE("Scan stop", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 1, 0) == 0);
    scan_stop(&s);
    REQUIRE(scan_running(&s) == false);
    REQUIRE(scan_tick(&s, 1000, true) == SCAN_END);
    REQUIRE(scan_next(&s, 1000) == SCAN_END);
    REQUIRE(scan_home(&s) == 1);
}

TEST_CASE("Scan clock wraps round", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    const uint32_t start = UINT32_MAX - 50;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, start) == 0);
    REQUIRE(scan_tick(&s, start + GUARD_MS - 1, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s) == false);
    REQUIRE(scan_tick(&s, start + GUARD_MS, true) == SCAN_STAY);
    REQUIRE(scan_stopped(&s));
}

static constexpr uint16_t PRIORITY_MS = 2000;

/*
 * The fake receiver of the priority entry, position count.
 */
static bool heardAt(const fakeList &list, const scan *s, const uint32_t count)
{
    const uint32_t pos = scan_position(s);
    const uint32_t bit = (pos == count) ? 31 : pos;
    return (list.signalMask & (1u << bit)) != 0;
}

static scanAction runPriority(scan *s, const fakeList &list, uint32_t &now,
                              const uint32_t end, const uint32_t count,
                              bool &visited)
{
    scanAction action = SCAN_STAY;

    while ((now < end) && (action != SCAN_END)) {
        now += TICK_MS;
        action = scan_tick(s, now, heardAt(list, s, count));
        if (scan_onPriority(s))
            visited = true;
    }

    return action;
}

TEST_CASE("Scan priority entry while seeking", "[scan]")
{
    scan s;
    fakeList list = { 0, 0 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;
    bool visited = false;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    scan_setPriority(&s, PRIORITY_MS, true, now);

    // Not before the interval
    runPriority(&s, list, now, PRIORITY_MS - TICK_MS, 4, visited);
    REQUIRE(visited == false);

    // Then once, and back to the list, on the entry after the one left
    uint32_t left = 0;
    while (scan_onPriority(&s) == false) {
        left = scan_position(&s);
        now += TICK_MS;
        scan_tick(&s, now, false);
    }
    REQUIRE(scan_position(&s) == 4);
    REQUIRE(scan_stopped(&s) == false);

    scanAction action = SCAN_STAY;
    while (action == SCAN_STAY) {
        now += TICK_MS;
        action = scan_tick(&s, now, false);
    }
    REQUIRE(action == SCAN_TUNE);
    REQUIRE(scan_onPriority(&s) == false);
    REQUIRE(scan_position(&s) == (left + 1) % 4);
}

TEST_CASE("Scan stops on priority activity", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 31 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;
    bool visited = false;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    scan_setPriority(&s, PRIORITY_MS, true, now);
    runPriority(&s, list, now, 4000, 4, visited);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_onPriority(&s));
    REQUIRE(scan_position(&s) == 4);

    // The signal drops: the hang time, then on from the entry left
    list.signalMask = 0;
    const scanAction action = runPriority(&s, list, now, now + HANG_MS, 4,
                                          visited);
    REQUIRE(action == SCAN_TUNE);
    REQUIRE(scan_onPriority(&s) == false);
    REQUIRE(scan_position(&s) < 4);
}

TEST_CASE("Scan looks at the priority entry while stopped", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 1 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;
    bool visited = false;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    scan_setPriority(&s, PRIORITY_MS, true, now);
    runPriority(&s, list, now, 500, 4, visited);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 1);

    // Held on 1: a look at the priority, then back to the stop on 1
    runPriority(&s, list, now, 2500, 4, visited);
    REQUIRE(visited);
    REQUIRE(scan_onPriority(&s) == false);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 1);

    // Hang time on 1 still counts from its last activity
    list.signalMask = 0;
    const uint32_t dropped = now;
    runPriority(&s, list, now, dropped + HANG_MS + 400, 4, visited);
    REQUIRE(scan_stopped(&s) == false);
}

TEST_CASE("Scan delete on the priority turns it off", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 31 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;
    bool visited = false;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    scan_setPriority(&s, PRIORITY_MS, true, now);
    runPriority(&s, list, now, 4000, 4, visited);
    REQUIRE(scan_onPriority(&s));

    REQUIRE(scan_delete(&s) == 0);
    REQUIRE(scan_next(&s, now) == SCAN_TUNE);
    REQUIRE(scan_onPriority(&s) == false);

    visited = false;
    runPriority(&s, list, now, now + 10000, 4, visited);
    REQUIRE(visited == false);
}

TEST_CASE("Scan listening time per mode", "[scan]")
{
    REQUIRE(scan_listenTime(OPMODE_FM) == SCAN_LISTEN_FM_MS);
    REQUIRE(scan_listenTime(OPMODE_DMR) == SCAN_LISTEN_DMR_MS);
    REQUIRE(scan_listenTime(OPMODE_DMR2) == SCAN_LISTEN_DMR_MS);
    REQUIRE(scan_listenTime(OPMODE_M17) == SCAN_LISTEN_M17_MS);
    REQUIRE(scan_listenTime(OPMODE_YSF) == SCAN_LISTEN_YSF_MS);
    REQUIRE(scan_listenTime(OPMODE_RTTY) == 0);
    REQUIRE(scan_listenTime(OPMODE_NONE) == 0);
}

TEST_CASE("Scan listening time per channel", "[scan]")
{
    channel_t channel = {};

    channel.mode = OPMODE_FM;
    REQUIRE(scan_channelListenTime(&channel) == SCAN_LISTEN_FM_MS);
    channel.fm.rxToneEn = 1;
    REQUIRE(scan_channelListenTime(&channel) == SCAN_LISTEN_TONE_MS);

    channel.mode = OPMODE_M17;
    REQUIRE(scan_channelListenTime(&channel) == SCAN_LISTEN_M17_MS);
}

TEST_CASE("Scan settings checks and timing", "[scan]")
{
    settings_t settings = default_settings;
    scan_config cfg;

    SECTION("defaults")
    {
        scan_checkSettings(&settings);
        scan_configFromSettings(&settings, &cfg);
        REQUIRE(cfg.resume == SCAN_RESUME_CARRIER);
        REQUIRE(cfg.hangMs == SCAN_HANG_DEFAULT_MS);
        REQUIRE(cfg.dwellMs == SCAN_DWELL_DEFAULT_MS);
        REQUIRE(cfg.guardMs == SCAN_GUARD_MS);
    }

    SECTION("erased fields become defaults")
    {
        settings.scanResume = 3;
        settings.scanHang = 0xFF;
        settings.scanDwell = 0xFF;
        scan_checkSettings(&settings);
        REQUIRE(settings.scanResume == SCAN_RESUME_CARRIER);
        REQUIRE(settings.scanHang * SCAN_SETTING_STEP_MS
                == SCAN_HANG_DEFAULT_MS);
        REQUIRE(settings.scanDwell * SCAN_SETTING_STEP_MS
                == SCAN_DWELL_DEFAULT_MS);
    }

    SECTION("values in range are kept")
    {
        settings.scanResume = SCAN_RESUME_NEVER;
        settings.scanHang = SCAN_HANG_MIN_MS / SCAN_SETTING_STEP_MS;
        settings.scanDwell = SCAN_DWELL_MAX_MS / SCAN_SETTING_STEP_MS;
        scan_checkSettings(&settings);
        scan_configFromSettings(&settings, &cfg);
        REQUIRE(cfg.resume == SCAN_RESUME_NEVER);
        REQUIRE(cfg.hangMs == SCAN_HANG_MIN_MS);
        REQUIRE(cfg.dwellMs == SCAN_DWELL_MAX_MS);
    }
}

TEST_CASE("Scan skip marks", "[scan]")
{
    scanSkip_clear();
    REQUIRE(scanSkip_count() == 0);
    REQUIRE(scanSkip_get(0) == false);

    REQUIRE(scanSkip_set(0, true) == 0);
    REQUIRE(scanSkip_set(2999, true) == 0);
    REQUIRE(scanSkip_set(2999, true) == 0);
    REQUIRE(scanSkip_count() == 2);
    REQUIRE(scanSkip_get(0));
    REQUIRE(scanSkip_get(2999));
    REQUIRE(scanSkip_get(1) == false);

    REQUIRE(scanSkip_set(0, false) == 0);
    REQUIRE(scanSkip_get(0) == false);
    REQUIRE(scanSkip_set(0, false) == 0);
    REQUIRE(scanSkip_count() == 1);

    REQUIRE(scanSkip_set(UINT16_MAX, true) == -EINVAL);
    REQUIRE(scanSkip_get(UINT16_MAX) == false);

    scanSkip_clear();
    for (uint16_t i = 0; i < SCAN_SKIP_SLOTS; i++)
        REQUIRE(scanSkip_set(i, true) == 0);
    REQUIRE(scanSkip_set(SCAN_SKIP_SLOTS, true) == -ENOSPC);
    REQUIRE(scanSkip_count() == SCAN_SKIP_SLOTS);
    scanSkip_clear();
    REQUIRE(scanSkip_count() == 0);
}

TEST_CASE("Scan channels left out until power-off", "[scan]")
{
    scanSkip_clear();
    REQUIRE(scanSkip_excluded(7) == false);

    // Apart from the saved marks
    REQUIRE(scanSkip_exclude(7, true) == 0);
    REQUIRE(scanSkip_exclude(7, true) == 0);
    REQUIRE(scanSkip_excluded(7));
    REQUIRE(scanSkip_get(7) == false);
    REQUIRE(scanSkip_count() == 0);

    REQUIRE(scanSkip_exclude(7, false) == 0);
    REQUIRE(scanSkip_excluded(7) == false);

    REQUIRE(scanSkip_exclude(UINT16_MAX, true) == -EINVAL);
    REQUIRE(scanSkip_excluded(UINT16_MAX) == false);

    for (uint16_t i = 0; i < SCAN_SKIP_SLOTS; i++)
        REQUIRE(scanSkip_exclude(i, true) == 0);
    REQUIRE(scanSkip_exclude(SCAN_SKIP_SLOTS, true) == -ENOSPC);

    scanSkip_clear();
    REQUIRE(scanSkip_excluded(0) == false);
}

TEST_CASE("Scan priority, PTT and skip settings", "[scan]")
{
    settings_t settings = default_settings;
    uint16_t channel = 0;

    SECTION("defaults")
    {
        scan_checkSettings(&settings);
        REQUIRE(settings.scanPtt == SCAN_PTT_JUMP);
        REQUIRE(settings.scanPriorityTime == SCAN_PRIORITY_DEFAULT_S);
        REQUIRE(scan_priorityChannel(&settings, &channel) == false);
    }

    SECTION("erased")
    {
        settings.scanResume = 3;
        settings.scanPtt = 1;
        settings.scanDelete = 1;
        settings.scanPriority = 0xFFFF;
        settings.scanPriorityTime = 0xFF;
        for (size_t i = 0; i < SCAN_SKIP_SLOTS; i++)
            settings.scanSkip[i] = 0xFFFF;
        scan_checkSettings(&settings);
        REQUIRE(settings.scanPtt == SCAN_PTT_JUMP);
        REQUIRE(settings.scanDelete == SCAN_DELETE_SCAN);
        REQUIRE(settings.scanPriority == 0);
        REQUIRE(settings.scanPriorityTime == SCAN_PRIORITY_DEFAULT_S);
        for (size_t i = 0; i < SCAN_SKIP_SLOTS; i++)
            REQUIRE(settings.scanSkip[i] == 0);
    }

    SECTION("set")
    {
        settings.scanPtt = SCAN_PTT_STAY;
        settings.scanPriority = 5;
        settings.scanPriorityTime = SCAN_PRIORITY_MAX_S;
        scan_checkSettings(&settings);
        REQUIRE(settings.scanPtt == SCAN_PTT_STAY);
        REQUIRE(scan_priorityChannel(&settings, &channel));
        REQUIRE(channel == 4);
        REQUIRE(settings.scanPriorityTime == SCAN_PRIORITY_MAX_S);
    }
}

TEST_CASE("Scan priority not looked at on a stop", "[scan]")
{
    scan s;
    fakeList list = { 0, 1u << 1 };
    const scan_config cfg = makeConfig(SCAN_RESUME_CARRIER);
    uint32_t now = 0;
    bool visited = false;

    REQUIRE(scan_start(&s, &FAKE_OPS, &list, &cfg, 4, 0, now) == 0);
    scan_setPriority(&s, PRIORITY_MS, false, now);
    runPriority(&s, list, now, 500, 4, visited);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 1);

    // Held on 1 well past the interval: no look at the priority
    visited = false;
    runPriority(&s, list, now, 500 + 4 * PRIORITY_MS, 4, visited);
    REQUIRE(visited == false);
    REQUIRE(scan_stopped(&s));
    REQUIRE(scan_position(&s) == 1);
}

TEST_CASE("Scan guard and listen settings", "[scan]")
{
    settings_t settings = default_settings;
    struct scan_config cfg;
    channel_t channel = {};

    SECTION("defaults are today's times")
    {
        scan_checkSettings(&settings);
        scan_configFromSettings(&settings, &cfg);
        REQUIRE(cfg.guardMs == SCAN_GUARD_MS);
        REQUIRE(settings.scanPriorityOnStop == 1);
        REQUIRE(SCAN_LISTEN_KINDS == SCAN_LISTEN_SLOTS);
        channel.mode = OPMODE_FM;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_FM_MS);
        channel.fm.rxToneEn = 1;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_TONE_MS);
        channel.mode = OPMODE_DMR;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_DMR_MS);
        channel.mode = OPMODE_M17;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_M17_MS);
        channel.mode = OPMODE_YSF;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_YSF_MS);
        channel.mode = OPMODE_RTTY;
        REQUIRE(scan_channelListenSetting(&settings, &channel) == 0);
    }

    SECTION("changed")
    {
        settings.scanGuard = 15;
        settings.scanListen[SCAN_LISTEN_KIND_M17] = 40;
        scan_checkSettings(&settings);
        scan_configFromSettings(&settings, &cfg);
        REQUIRE(cfg.guardMs == 150);
        channel.mode = OPMODE_M17;
        REQUIRE(scan_channelListenSetting(&settings, &channel) == 400);
    }

    SECTION("erased or out of range")
    {
        settings.scanGuard = 0xFF;
        for (size_t i = 0; i < SCAN_LISTEN_SLOTS; i++)
            settings.scanListen[i] = (i % 2) ? 0xFF : 0;
        scan_checkSettings(&settings);
        REQUIRE(settings.scanGuard * SCAN_TIME_UNIT_MS == SCAN_GUARD_MS);
        channel.mode = OPMODE_FM;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_FM_MS);
        channel.mode = OPMODE_DMR;
        REQUIRE(scan_channelListenSetting(&settings, &channel)
                == SCAN_LISTEN_DMR_MS);
    }
}

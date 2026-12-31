/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <vector>

#include "core/dualwatch.h"
#include "rtx/rtx.h"

static constexpr uint32_t TICK_MS = 25; // UI thread period
static constexpr uint16_t QUIET_MS = 3000;
static constexpr uint16_t INTERVAL_MS = 1500;
static constexpr uint16_t GUARD_MS = 90;
static constexpr uint16_t HANG_MS = 2000;
static constexpr uint16_t LISTEN_MS = 60;

static dualwatch_config makeConfig(const uint8_t mode)
{
    dualwatch_config cfg;
    cfg.quietMs = QUIET_MS;
    cfg.intervalMs = INTERVAL_MS;
    cfg.guardMs = GUARD_MS;
    cfg.hangMs = HANG_MS;
    cfg.mode = mode;
    cfg.alert = DUAL_ALERT_ONCE;
    return cfg;
}

/*
 * A fake receiver: whether each side carries a signal, and which side is
 * tuned, as the UI would tune it.
 */
struct fakeRadio {
    bool homeSignal;
    bool otherSignal;
    bool away;
    uint32_t peeks;
    uint32_t alerts;
    uint32_t holds;
    uint32_t heard;
};

static dualAction step(dualwatch *dw, fakeRadio &radio, uint32_t &now)
{
    now += TICK_MS;
    const bool heard = radio.away ? radio.otherSignal : radio.homeSignal;
    const dualAction action = dualwatch_tick(dw, now, heard);

    switch (action) {
        case DUAL_PEEK:
            radio.away = true;
            radio.peeks++;
            break;
        case DUAL_HOLD:
            radio.holds++;
            break;
        case DUAL_ALERT:
            radio.alerts++;
            radio.away = false;
            break;
        case DUAL_HEARD:
            radio.heard++;
            radio.away = false;
            break;
        case DUAL_HOME:
            radio.away = false;
            break;
        default:
            break;
    }

    return action;
}

static void runUntil(dualwatch *dw, fakeRadio &radio, uint32_t &now,
                     const uint32_t end)
{
    while (now < end)
        step(dw, radio, now);
}

static channel_t fmChannel(const uint32_t freq)
{
    channel_t ch;
    memset(&ch, 0x00, sizeof(ch));
    ch.mode = OPMODE_FM;
    ch.rx_frequency = freq;
    ch.tx_frequency = freq;
    return ch;
}

TEST_CASE("Dual watch waits for a quiet home", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 1000;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    REQUIRE(dualwatch_state(&dw) == DUAL_AT_HOME);

    SECTION("First peek after the quiet time")
    {
        runUntil(&dw, radio, now, 1000 + QUIET_MS - TICK_MS);
        REQUIRE(radio.peeks == 0);
        runUntil(&dw, radio, now, 1000 + QUIET_MS + TICK_MS);
        REQUIRE(radio.peeks == 1);
        REQUIRE(dualwatch_state(&dw) == DUAL_PEEKING);
    }

    SECTION("No peek while home is busy")
    {
        radio.homeSignal = true;
        runUntil(&dw, radio, now, 20000);
        REQUIRE(radio.peeks == 0);

        // Quiet again: peeks come back after the quiet time
        const uint32_t dropped = now;
        radio.homeSignal = false;
        runUntil(&dw, radio, now, dropped + QUIET_MS - TICK_MS);
        REQUIRE(radio.peeks == 0);
        runUntil(&dw, radio, now, dropped + QUIET_MS + TICK_MS);
        REQUIRE(radio.peeks == 1);
    }

    SECTION("Activity in the guard after a retune home is ignored")
    {
        runUntil(&dw, radio, now, 1000 + QUIET_MS + TICK_MS);
        REQUIRE(radio.away);

        // The peek ends: guard + listen, then home
        while (radio.away)
            step(&dw, radio, now);

        // A stale flag right after the retune does not count as home busy
        radio.homeSignal = true;
        step(&dw, radio, now);
        radio.homeSignal = false;
        const uint32_t back = now;
        runUntil(&dw, radio, now, back + INTERVAL_MS + TICK_MS);
        REQUIRE(radio.peeks == 2);
    }
}

TEST_CASE("Dual watch peek interval and length", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 0;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);

    // Peeks: first at the quiet time, then one interval after each return
    uint32_t peekAt = 0;
    uint32_t homeAt = 0;
    uint32_t awayMs = 0;
    int peeks = 0;
    while (peeks < 4) {
        const dualAction action = step(&dw, radio, now);
        if (action == DUAL_PEEK) {
            const uint32_t wait = (peeks == 0) ? QUIET_MS : INTERVAL_MS;
            REQUIRE((now - homeAt) >= wait);
            REQUIRE((now - homeAt) < (wait + 2 * TICK_MS));
            peekAt = now;
            peeks++;
        } else if (action == DUAL_HOME) {
            awayMs = now - peekAt;
            homeAt = now;
            REQUIRE(awayMs >= (GUARD_MS + LISTEN_MS));
            REQUIRE(awayMs <= (GUARD_MS + LISTEN_MS + TICK_MS));
        }
    }

    REQUIRE(radio.holds == 0);
}

TEST_CASE("Dual watch switch mode holds the other side", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 0;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    radio.otherSignal = true;

    runUntil(&dw, radio, now, QUIET_MS + GUARD_MS + 2 * TICK_MS);
    REQUIRE(radio.holds == 1);
    REQUIRE(dualwatch_state(&dw) == DUAL_HOLDING);

    // Stays while the signal lasts
    runUntil(&dw, radio, now, now + 10000);
    REQUIRE(radio.away);
    REQUIRE(radio.peeks == 1);

    // Back home a hang time after it drops
    radio.otherSignal = false;
    const uint32_t dropped = now;
    runUntil(&dw, radio, now, dropped + HANG_MS - TICK_MS);
    REQUIRE(radio.away);
    runUntil(&dw, radio, now, dropped + HANG_MS + TICK_MS);
    REQUIRE(radio.away == false);
    REQUIRE(dualwatch_state(&dw) == DUAL_AT_HOME);
}

TEST_CASE("Dual watch stay mode alerts once per signal", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_STAY);
    uint32_t now = 0;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    radio.otherSignal = true;

    runUntil(&dw, radio, now, 20000);
    REQUIRE(radio.holds == 0);
    REQUIRE(radio.alerts == 1);
    REQUIRE(radio.peeks > 5);
    REQUIRE(radio.away == false);

    // The signal goes; a peek hears nothing; it comes back: a new alert
    radio.otherSignal = false;
    runUntil(&dw, radio, now, now + 3000);
    radio.otherSignal = true;
    runUntil(&dw, radio, now, now + 3000);
    REQUIRE(radio.alerts == 2);
}

TEST_CASE("Dual watch without another side to watch", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 0;

    dualwatch_start(&dw, &cfg, LISTEN_MS, 0, now);
    runUntil(&dw, radio, now, 20000);
    REQUIRE(radio.peeks == 0);
}

TEST_CASE("Dual watch goes home on demand", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 0;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    REQUIRE(dualwatch_home(&dw, now) == DUAL_NONE);

    radio.otherSignal = true;
    runUntil(&dw, radio, now, QUIET_MS + GUARD_MS + 2 * TICK_MS);
    REQUIRE(radio.away);

    // PTT or a key: home now, and home counts as busy from now
    REQUIRE(dualwatch_home(&dw, now) == DUAL_HOME);
    radio.away = false;
    const uint32_t back = now;
    runUntil(&dw, radio, now, back + QUIET_MS - TICK_MS);
    REQUIRE(radio.peeks == 1);
    runUntil(&dw, radio, now, back + QUIET_MS + TICK_MS);
    REQUIRE(radio.peeks == 2);
}

TEST_CASE("Dual watch same reception", "[dualwatch]")
{
    settings_t settings = default_settings;
    scan_checkSettings(&settings);
    channel_t a = fmChannel(145500000);
    channel_t b = fmChannel(145500000);

    REQUIRE(dualwatch_sameReception(&a, &b));
    REQUIRE(dualwatch_listenTime(&settings, &b, &a) == 0);

    SECTION("Other frequency")
    {
        b.rx_frequency = 433500000;
        REQUIRE(dualwatch_sameReception(&a, &b) == false);
        REQUIRE(dualwatch_listenTime(&settings, &b, &a) == SCAN_LISTEN_FM_MS);
    }

    SECTION("Same frequency, an RX tone on one side")
    {
        b.fm.rxToneEn = 1;
        REQUIRE(dualwatch_sameReception(&a, &b) == false);
        REQUIRE(dualwatch_listenTime(&settings, &b, &a) == SCAN_LISTEN_TONE_MS);
    }

    SECTION("DMR with different colour codes")
    {
        a.mode = OPMODE_DMR;
        b.mode = OPMODE_DMR;
        a.dmr.rxColorCode = 1;
        b.dmr.rxColorCode = 1;
        REQUIRE(dualwatch_sameReception(&a, &b));
        b.dmr.rxColorCode = 2;
        REQUIRE(dualwatch_sameReception(&a, &b) == false);
        REQUIRE(dualwatch_listenTime(&settings, &b, &a) == SCAN_LISTEN_DMR_MS);
    }

    SECTION("A mode the receiver cannot detect")
    {
        b.rx_frequency = 433500000;
        b.mode = OPMODE_RTTY;
        REQUIRE(dualwatch_listenTime(&settings, &b, &a) == 0);
    }
}

TEST_CASE("Dual watch settings check", "[dualwatch]")
{
    settings_t s = default_settings;

    dualwatch_checkSettings(&s);
    REQUIRE(s.dualQuiet == DUAL_QUIET_DEFAULT_MS / DUAL_SETTING_STEP_MS);
    REQUIRE(s.dualInterval == DUAL_INTERVAL_DEFAULT_MS / DUAL_SETTING_STEP_MS);
    REQUIRE(s.dualVfoB.mode != OPMODE_NONE);
    REQUIRE(s.dualVfoB.rx_frequency != 0);

    // Erased flash
    memset(&s, 0xFF, sizeof(s));
    dualwatch_checkSettings(&s);
    REQUIRE(s.dualQuiet == DUAL_QUIET_DEFAULT_MS / DUAL_SETTING_STEP_MS);
    REQUIRE(s.dualInterval == DUAL_INTERVAL_DEFAULT_MS / DUAL_SETTING_STEP_MS);
    REQUIRE(s.dualVfoB.mode == OPMODE_FM);

    // A valid VFO is kept
    s.dualVfoB.rx_frequency = 145500000;
    s.dualVfoB.tx_frequency = 145500000;
    s.dualVfoB.mode = OPMODE_FM;
    s.dualQuiet = 50;
    dualwatch_checkSettings(&s);
    REQUIRE(s.dualVfoB.rx_frequency == 145500000);
    REQUIRE(s.dualQuiet == 50);

    dualwatch_config cfg;
    dualwatch_configFromSettings(&s, &cfg);
    REQUIRE(cfg.quietMs == 5000);
    REQUIRE(cfg.guardMs == DUAL_GUARD_DEFAULT_MS);
    REQUIRE(cfg.hangMs == DUAL_HANG_DEFAULT_MS);
    REQUIRE(cfg.alert == DUAL_ALERT_ONCE);
}

TEST_CASE("Dual watch stay mode alert choices", "[dualwatch]")
{
    dualwatch dw;
    fakeRadio radio = {};
    dualwatch_config cfg = makeConfig(DUAL_STAY);
    uint32_t now = 0;

    SECTION("Every peek")
    {
        cfg.alert = DUAL_ALERT_EVERY;
        dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
        radio.otherSignal = true;
        runUntil(&dw, radio, now, 20000);
        REQUIRE(radio.alerts == radio.peeks);
        REQUIRE(radio.alerts > 5);
    }

    SECTION("Never")
    {
        cfg.alert = DUAL_ALERT_NEVER;
        dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
        radio.otherSignal = true;
        runUntil(&dw, radio, now, 20000);
        REQUIRE(radio.alerts == 0);
        REQUIRE(radio.heard == 1);
    }
}

/*
 * A receiver for a watch with a list: which entries carry a signal, and the
 * entry tuned, with the order they were looked at.
 */
struct listRadio {
    uint32_t signals; // Bit per entry
    uint8_t tuned;
    std::vector<uint8_t> peeks;
    std::vector<uint8_t> alerts;
};

static dualAction listStep(dualwatch *dw, listRadio &radio, uint32_t &now)
{
    now += TICK_MS;
    const bool heard = ((radio.signals >> radio.tuned) & 1) != 0;
    const dualAction action = dualwatch_tick(dw, now, heard);

    if (action == DUAL_PEEK) {
        radio.tuned = dualwatch_entry(dw);
        radio.peeks.push_back(radio.tuned);
    } else if ((action != DUAL_NONE) && (action != DUAL_HOLD)) {
        if (action == DUAL_ALERT)
            radio.alerts.push_back(dualwatch_entry(dw));
        radio.tuned = DUAL_ENTRY_HOME;
    }

    return action;
}

static void listRun(dualwatch *dw, listRadio &radio, uint32_t &now,
                    const uint32_t ms)
{
    const uint32_t end = now + ms;
    while (now < end)
        listStep(dw, radio, now);
}

TEST_CASE("Dual watch looks at a list in turn", "[dualwatch]")
{
    // The second channel of the list is left out
    static const uint16_t listen[] = { LISTEN_MS, 0, LISTEN_MS };
    dualwatch dw;
    listRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_SWITCH);
    uint32_t now = 1000;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    dualwatch_setList(&dw, listen, 3, DUAL_ROUND_ONE);

    SECTION("One at each interval")
    {
        listRun(&dw, radio, now, QUIET_MS + TICK_MS);
        REQUIRE(radio.peeks == std::vector<uint8_t>{ 1 });
        listRun(&dw, radio, now, 5 * INTERVAL_MS);
        const std::vector<uint8_t> first(radio.peeks.begin(),
                                         radio.peeks.begin() + 5);
        REQUIRE(first == std::vector<uint8_t>{ 1, 2, 4, 1, 2 });
    }

    SECTION("Only the list, the other side cannot be watched")
    {
        dualwatch_start(&dw, &cfg, LISTEN_MS, 0, now);
        dualwatch_setList(&dw, listen, 3, DUAL_ROUND_ONE);
        listRun(&dw, radio, now, QUIET_MS + 3 * INTERVAL_MS);
        REQUIRE(radio.peeks[0] == 2);
        REQUIRE(radio.peeks[1] == 4);
        REQUIRE(radio.peeks[2] == 2);
    }

    SECTION("Nothing to watch never leaves home")
    {
        static const uint16_t none[] = { 0, 0 };
        dualwatch_start(&dw, &cfg, LISTEN_MS, 0, now);
        dualwatch_setList(&dw, none, 2, DUAL_ROUND_ALL);
        listRun(&dw, radio, now, 20000);
        REQUIRE(radio.peeks.empty());
    }

    SECTION("Stays on a signal of the list, then goes on after it")
    {
        radio.signals = 1U << 2;
        while (listStep(&dw, radio, now) != DUAL_HOLD)
            REQUIRE(now < 20000);
        REQUIRE(dualwatch_entry(&dw) == 2);
        listRun(&dw, radio, now, 5000);
        REQUIRE(radio.tuned == 2);
        radio.signals = 0;
        while (listStep(&dw, radio, now) != DUAL_HOME)
            REQUIRE(now < 40000);
        REQUIRE(radio.tuned == DUAL_ENTRY_HOME);
        while (listStep(&dw, radio, now) != DUAL_PEEK)
            REQUIRE(now < 40000);
        REQUIRE(radio.tuned == 4);
    }

    SECTION("PTT or a key goes home")
    {
        listRun(&dw, radio, now, QUIET_MS + TICK_MS);
        REQUIRE(dualwatch_home(&dw, now) == DUAL_HOME);
        REQUIRE(dualwatch_state(&dw) == DUAL_AT_HOME);
    }
}

TEST_CASE("Dual watch looks at a whole list at once", "[dualwatch]")
{
    static const uint16_t listen[] = { LISTEN_MS, 0, LISTEN_MS };
    dualwatch dw;
    listRadio radio = {};
    const dualwatch_config cfg = makeConfig(DUAL_STAY);
    uint32_t now = 1000;

    dualwatch_start(&dw, &cfg, LISTEN_MS, LISTEN_MS, now);
    dualwatch_setList(&dw, listen, 3, DUAL_ROUND_ALL);

    listRun(&dw, radio, now, QUIET_MS + 4 * (GUARD_MS + LISTEN_MS + TICK_MS));
    REQUIRE(radio.peeks == std::vector<uint8_t>{ 1, 2, 4 });
    REQUIRE(radio.tuned == DUAL_ENTRY_HOME);

    // Two busy channels alert once each, the round goes on after an alert
    radio.signals = (1U << 1) | (1U << 4);
    listRun(&dw, radio, now, 10 * INTERVAL_MS);
    REQUIRE(radio.alerts == std::vector<uint8_t>{ 1, 4 });

    // One falls silent and comes back: it alerts again
    radio.signals = 1U << 1;
    listRun(&dw, radio, now, 6 * INTERVAL_MS);
    radio.signals = (1U << 1) | (1U << 4);
    listRun(&dw, radio, now, 6 * INTERVAL_MS);
    REQUIRE(radio.alerts == std::vector<uint8_t>{ 1, 4, 4 });
}

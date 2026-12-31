/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <set>
#include <string>

#include "core/hostlink.h"
#include "core/hostlink_config.h"
#include "core/hostlink_kiss.h"
#include "core/hostlink_m17.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_xfer.h"
#include "core/script_guard.h"
#include "core/settings_table.h"

static constexpr uint32_t FREQ = 433500000;
static constexpr struct scriptTxLimits LIMITS = {
    433050000, 434790000, 10000, 10, true,
};

static uint8_t access(uint8_t cmd, uint8_t op, size_t len = 1)
{
    const uint8_t payload[8] = { op, 1 };
    return scriptGuard_access(cmd, payload, len);
}

static struct scriptTxRadio radioOn(uint32_t freq)
{
    struct scriptTxRadio radio = {};
    radio.freq[0] = freq;
    return radio;
}

TEST_CASE("Every transmitting command needs the permission", "[script]")
{
    // The whole set, by command and operation
    const std::set<std::pair<int, int>> transmitting = {
        { HOSTLINK_CMD_SSTV, HOSTLINK_SSTV_SEND },
        { HOSTLINK_CMD_RECORDER, HOSTLINK_RECORDER_SEND },
        { HOSTLINK_CMD_KISS, HOSTLINK_KISS_SEND },
        { HOSTLINK_CMD_M17, HOSTLINK_M17_BERT },
        { HOSTLINK_CMD_M17, HOSTLINK_M17_COMMAND },
        { HOSTLINK_CMD_XFER, HOSTLINK_XFER_SEND },
        { HOSTLINK_CMD_XFER, HOSTLINK_XFER_SHARE },
    };
    const std::set<int> always = {
        HOSTLINK_CMD_SEND_SMS,
        HOSTLINK_CMD_SEND_DMR_DATA,
        HOSTLINK_CMD_SEND_DMR_BURSTS,
        HOSTLINK_CMD_AUDIO,
    };

    for (int cmd = 0; cmd < 256; cmd++) {
        for (int op = 0; op < 256; op++) {
            const bool transmits = (always.count(cmd) != 0)
                                || (transmitting.count({ cmd, op }) != 0)
                                || ((cmd == HOSTLINK_CMD_PTT) && (op != 0));
            INFO("command " << cmd << " op " << op);
            REQUIRE((access(cmd, op) == SCRIPT_ACCESS_TRANSMIT) == transmits);
        }
    }

    REQUIRE(scriptGuard_access(HOSTLINK_CMD_PTT, nullptr, 0)
            == SCRIPT_ACCESS_TRANSMIT);
    REQUIRE(access(HOSTLINK_CMD_PTT, 0, 2) == SCRIPT_ACCESS_TRANSMIT);
}

TEST_CASE("Dangerous and unknown commands are always refused", "[script]")
{
    for (const uint8_t cmd :
         { HOSTLINK_CMD_KEY, HOSTLINK_CMD_SCRIPT, HOSTLINK_CMD_NVM_WRITE,
           HOSTLINK_CMD_FS_WRITE, HOSTLINK_CMD_FS_FORMAT }) {
        for (int op = 0; op < 256; op++)
            REQUIRE(access(cmd, op) == SCRIPT_ACCESS_DENIED);
    }

    REQUIRE(access(HOSTLINK_CMD_KISS, HOSTLINK_KISS_START)
            == SCRIPT_ACCESS_DENIED);
    REQUIRE(access(0xFE, 0) == SCRIPT_ACCESS_DENIED);
    REQUIRE(scriptGuard_access(HOSTLINK_CMD_RECORDER, nullptr, 0)
            == SCRIPT_ACCESS_DENIED);

    // A profile, without what it must ask for
    const uint8_t load[] = { HOSTLINK_CONFIG_PROFILE_LOAD, 0, 'a' };
    const uint8_t loadAll[] = { HOSTLINK_CONFIG_PROFILE_LOAD, 1, 'a' };
    REQUIRE(scriptGuard_access(HOSTLINK_CMD_CONFIG, load, sizeof(load))
            == SCRIPT_ACCESS_ALLOWED);
    REQUIRE(scriptGuard_access(HOSTLINK_CMD_CONFIG, loadAll, sizeof(loadAll))
            == SCRIPT_ACCESS_DENIED);
    REQUIRE(access(HOSTLINK_CMD_CONFIG, HOSTLINK_CONFIG_SET)
            == SCRIPT_ACCESS_DENIED);

    // An operation past the mask is not taken for a low one
    REQUIRE(access(HOSTLINK_CMD_RECORDER, 32) == SCRIPT_ACCESS_DENIED);
}

TEST_CASE("Settings scripts may write", "[script]")
{
    size_t writable = 0;

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        const std::string name = settings_info(id)->name;
        INFO(name);
        if (scriptGuard_settingWritable(id) == false)
            continue;
        writable++;
        for (const char *part : { "tx", "ptt", "pin", "script", "beacon",
                                  "power", "callsign", "_id", "vox", "reply",
                                  "_ack", "usb", "repeat", "digi", "igate" })
            REQUIRE(name.find(part) == std::string::npos);
    }
    REQUIRE(writable > 20);

    for (const char *name :
         { "script_tx", "script_boot", "script_tx_time", "script_tx_share",
           "script_tx_low_hz", "script_tx_high_hz", "pin" }) {
        const uint16_t id = settings_find(name, strlen(name));
        INFO(name);
        REQUIRE(id < SETTING_COUNT);
        REQUIRE_FALSE(scriptGuard_settingWritable(id));
    }
    REQUIRE_FALSE(scriptGuard_settingWritable(SETTING_COUNT));
    REQUIRE_FALSE(scriptGuard_settingReadable(SETTING_COUNT));
    REQUIRE_FALSE(scriptGuard_settingReadable(settings_find("pin", 3)));
}

TEST_CASE("Checks before a transmission", "[script]")
{
    struct scriptAirtime air = {};
    struct scriptTxLimits limits = LIMITS;
    struct scriptTxRadio radio = radioOn(FREQ);

    REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == 0);

    limits.enabled = false;
    REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == -EACCES);
    limits = LIMITS;

    radio.txDisabled = true;
    REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == -EPERM);
    radio = radioOn(FREQ);
    radio.busy = true;
    REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == -EBUSY);

    for (const uint32_t freq : { LIMITS.low - 1, LIMITS.high + 1 }) {
        radio = radioOn(freq);
        REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == -ERANGE);
    }
    for (const uint32_t freq : { LIMITS.low, LIMITS.high }) {
        radio = radioOn(freq);
        REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == 0);
    }

    // The other side of dual watch, and the running configuration
    for (size_t i = 1; i < SCRIPT_TX_FREQS; i++) {
        radio = radioOn(FREQ);
        radio.freq[i] = 145500000;
        REQUIRE(scriptGuard_transmit(&air, &limits, &radio, 1000) == -ERANGE);
    }
}

/*
 * Follow a transmission until it must end; returns how long that took, or
 * the whole time.
 */
static uint32_t follow(struct scriptAirtime *air, uint32_t *now, uint32_t ms,
                       uint32_t freq = FREQ, bool ptt = false)
{
    for (uint32_t t = 0; t < ms; t += 5) {
        *now += 5;
        if (scriptGuard_watch(air, &LIMITS, freq, ptt, *now))
            return t;
    }
    return ms;
}

TEST_CASE("Limits during a transmission", "[script]")
{
    struct scriptAirtime air = {};
    const struct scriptTxRadio radio = radioOn(FREQ);
    uint32_t now = UINT32_MAX - 20000; // Over the wrap of the tick

    air.refilled = now;

    SECTION("the user's own are left alone")
    {
        REQUIRE(follow(&air, &now, 100000) == 100000);
        REQUIRE(air.used == 0);
    }

    SECTION("the longest transmission")
    {
        REQUIRE(scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0);
        const uint32_t ended = follow(&air, &now, 60000);
        REQUIRE(ended >= LIMITS.longest);
        REQUIRE(ended <= (LIMITS.longest + 10));
    }

    SECTION("a frequency outside, even a moment")
    {
        REQUIRE(scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0);
        REQUIRE(follow(&air, &now, 1000, 145500000) == 0);
    }

    SECTION("the permission taken back ends it")
    {
        struct scriptTxLimits off = LIMITS;
        off.enabled = false;
        REQUIRE(scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0);
        REQUIRE(follow(&air, &now, 1000) == 1000);
        REQUIRE(scriptGuard_watch(&air, &off, FREQ, false, now + 5));
    }

    SECTION("a repeat after an ACK timeout still counts")
    {
        REQUIRE(scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0);
        follow(&air, &now, 1000);
        follow(&air, &now, 11000, 0);
        REQUIRE(follow(&air, &now, 60000) < 60000);
    }

    SECTION("holding the PTT makes it the user's")
    {
        REQUIRE(scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0);
        REQUIRE(follow(&air, &now, 30000, FREQ, true) == 30000);
    }
}

TEST_CASE("Share of time", "[script]")
{
    struct scriptAirtime air = {};
    const struct scriptTxRadio radio = radioOn(FREQ);
    const uint32_t minutes10 = 600000;
    const uint32_t begin = 1000000;
    uint32_t now = begin;
    uint32_t onAir = 0;

    air.refilled = now;
    // As often and long as it may, for ten minutes
    while ((now - begin) < minutes10) {
        if (scriptGuard_transmit(&air, &LIMITS, &radio, now) == 0) {
            onAir += follow(&air, &now, 5000);
        }
        follow(&air, &now, 100, 0);
    }

    // The bucket of five minutes and its refill: 1.5 times the share
    const uint32_t share = minutes10 / 100 * LIMITS.share;
    REQUIRE(onAir > share);
    REQUIRE(onAir <= (share + share / 2 + 100));
    // Used up: refused, and refilled after a while
    follow(&air, &now, minutes10, 0);
    REQUIRE(air.used == 0);
}

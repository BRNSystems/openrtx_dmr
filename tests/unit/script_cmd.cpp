/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/hostlink.h"
#include "core/hostlink_config.h"
#include "core/hostlink_recorder.h"
#include "core/hostlink_scan.h"
#include "core/hostlink_xfer.h"
#include "core/script_cmd.h"
#include "core/settings_table.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"

using Words = std::vector<std::string>;
using Bytes = std::vector<uint8_t>;

static struct scriptRequest request;
static std::string joined; // Holds the value of a setting

static int encode(const Words &words)
{
    const int cmd = scriptCmd_find(words[0].data(), words[0].size());

    REQUIRE(cmd >= 0);
    joined.clear();
    for (size_t i = 1; i < words.size(); i++) {
        joined += words[i];
        joined.push_back('\0');
    }
    if (scriptCmd_countOk(cmd, words.size() - 1) == false)
        return -E2BIG;

    return scriptCmd_encode(cmd, joined.data(), words.size() - 1, &request);
}

static void requireBytes(const Words &words, uint8_t cmd, const Bytes &bytes)
{
    INFO(words[0] << " " << (words.size() > 1 ? words[1] : ""));
    REQUIRE(encode(words) == 0);
    REQUIRE(request.value == nullptr);
    REQUIRE(request.cmd == cmd);
    REQUIRE(Bytes(request.payload, request.payload + request.len) == bytes);
}

static Bytes withText(Bytes bytes, const std::string &text)
{
    bytes.insert(bytes.end(), text.begin(), text.end());
    return bytes;
}

TEST_CASE("Script commands become host link commands", "[script]")
{
    // 433.5 MHz is 0x19D6AF60
    const Bytes tuned = { 0x60, 0xAF, 0xD6, 0x19, 0, 0, 0, 0 };

    requireBytes({ "freq", "433.5" }, HOSTLINK_CMD_SET_FREQ, tuned);
    requireBytes({ "freq", "433500000" }, HOSTLINK_CMD_SET_FREQ, tuned);
    requireBytes({ "freq", "433.5", "433.5" }, HOSTLINK_CMD_SET_FREQ,
                 { 0x60, 0xAF, 0xD6, 0x19, 0x60, 0xAF, 0xD6, 0x19 });
    requireBytes({ "mode", "m17" }, HOSTLINK_CMD_SET_MODE, { OPMODE_M17 });
    requireBytes({ "power", "1000" }, HOSTLINK_CMD_SET_POWER,
                 { 0xE8, 3, 0, 0 });
    requireBytes({ "bandwidth", "25" }, HOSTLINK_CMD_SET_BANDWIDTH, { BW_25 });
    requireBytes({ "squelch", "-110" }, HOSTLINK_CMD_SET_SQUELCH, { 0x92 });
    requireBytes({ "dmr", "3", "2" }, HOSTLINK_CMD_SET_DMR, { 3, 2 });
    requireBytes({ "dmr", "--cc", "3", "--ts", "2" }, HOSTLINK_CMD_SET_DMR,
                 { 3, 2 });
    requireBytes({ "channel", "300" }, HOSTLINK_CMD_CHANNEL, { 0x2B, 1 });
    requireBytes({ "scan", "start", "mem" }, HOSTLINK_CMD_SCAN,
                 { HOSTLINK_SCAN_START, 0 });
    requireBytes({ "scan", "stop" }, HOSTLINK_CMD_SCAN, { HOSTLINK_SCAN_STOP });
    requireBytes({ "rec", "send", "a.wav" }, HOSTLINK_CMD_RECORDER,
                 withText({ HOSTLINK_RECORDER_SEND }, "/rec/a.wav"));
    requireBytes({ "rec", "play", "/x/a.wav" }, HOSTLINK_CMD_RECORDER,
                 withText({ HOSTLINK_RECORDER_PLAY }, "/x/a.wav"));
    requireBytes({ "sms", "513", "hi you" }, HOSTLINK_CMD_SEND_SMS,
                 withText({ SMS_TRANSPORT_DMR, 1, 2, 0, 0 }, "hi you"));
    requireBytes({ "cw", "CQ" }, HOSTLINK_CMD_SEND_SMS,
                 withText({ SMS_TRANSPORT_CW, 0, 0, 0, 0 }, "CQ"));
    requireBytes({ "xfer-cancel" }, HOSTLINK_CMD_XFER,
                 { HOSTLINK_XFER_CANCEL });
    requireBytes({ "profile", "home" }, HOSTLINK_CMD_CONFIG,
                 { HOSTLINK_CONFIG_PROFILE_LOAD, 0, 'h', 'o', 'm', 'e' });
    requireBytes({ "raw", "03", "0A0b" }, 0x03, { 0x0A, 0x0B });

    requireBytes({ "ptt", "1.5" }, HOSTLINK_CMD_PTT, { 1 });
    REQUIRE(request.holdMs == 1500);
}

TEST_CASE("Script commands refuse bad arguments", "[script]")
{
    const std::vector<Words> bad = {
        { "freq", "x" },
        { "freq", "" },
        { "freq", "433.5.1" },
        { "freq", "5000" },
        { "mode", "scope" },
        { "mode", "" },
        { "power", "1.5" },
        { "power", "-1" },
        { "squelch", "110" },
        { "squelch", "-200" },
        { "bandwidth", "20" },
        { "dmr", "1", "2", "3" },
        { "dmr", "300", "1" },
        { "channel", "0" },
        { "channel", "70000" },
        { "scan", "start" },
        { "scan", "begin", "mem" },
        { "dual", "c" },
        { "rec", "send" },
        { "rec", "erase", "a" },
        { "sms", "x", "hi" },
        { "ptt", "0" },
        { "ptt", "4000" },
        { "ptt", "-1" },
        { "raw", "0" },
        { "raw", "0g" },
        { "raw", "" },
        { "config", "get", "a=1" },
        { "config", "set", "a" },
        { "sms", "1", std::string(120, 'x') },
        { "aprs", std::string(100, 'x'), "hi" },
    };
    for (const Words &words : bad) {
        INFO(words[0] << " " << words[1]);
        REQUIRE(encode(words) == -EINVAL);
    }

    REQUIRE(encode({ "config", "set", "nothing=1" }) == -ENOENT);
    REQUIRE(encode({ "ping", "1" }) == -E2BIG);
    REQUIRE(scriptCmd_find("fre", 3) == -ENOENT);
    REQUIRE(scriptCmd_find("freqs", 5) == -ENOENT);
}

TEST_CASE("Script settings are named", "[script]")
{
    REQUIRE(encode({ "config", "set", "volume_lock=1" }) == 0);
    REQUIRE(request.setting == settings_find("volume_lock", 11));
    REQUIRE(std::string(request.value) == "1");
}

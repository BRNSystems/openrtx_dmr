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

#include "core/hostlink_ook.h"
#include "core/ook_rx.h"
#include "core/utils.h"

static struct ookMessage remote(const uint32_t code)
{
    struct ookMessage m = {};
    m.kind = OOK_KIND_REMOTE;
    m.protocol = OOK_PROTOCOL_EV1527;
    m.id = code;
    m.argument = 3;
    m.pulse_us = 350;
    m.humidity = OOK_NO_HUMIDITY;
    return m;
}

static struct ookMessage rolling()
{
    struct ookMessage m = {};
    m.kind = OOK_KIND_ROLLING;
    m.humidity = OOK_NO_HUMIDITY;
    return m;
}

/* A response, or the error in ret. */
static std::vector<uint8_t> ask(const std::vector<uint8_t> &arg, int &ret)
{
    uint8_t resp[512];
    size_t len = 0;
    ret = hostlink_ookCommand(arg.data(), arg.size(), resp, &len);
    REQUIRE(len <= sizeof(resp));
    return std::vector<uint8_t>(resp, resp + len);
}

TEST_CASE("Devices heard are listed, last first", "[ook]")
{
    struct ookHeard heard;
    struct ookMessage m = remote(1);

    REQUIRE(ookRx_get(0, &heard) == -EPERM);
    REQUIRE(ookRx_generation() == 0);
    REQUIRE_FALSE(ookRx_add(&m, 0));

    REQUIRE(ookRx_open() == 0);
    REQUIRE(ookRx_get(0, &heard) == -ENOENT);
    REQUIRE(ookRx_add(&m, 1000));
    m = remote(2);
    REQUIRE(ookRx_add(&m, 2000));
    m = remote(1);
    REQUIRE_FALSE(ookRx_add(&m, 3000));
    REQUIRE(ookRx_add(&m, 3000 + OOK_RX_NEW_MS));
    REQUIRE(ookRx_generation() == 4);

    REQUIRE(ookRx_get(0, &heard) == 0);
    REQUIRE(heard.message.id == 1);
    REQUIRE(heard.repeats == 3);
    REQUIRE(ookRx_get(1, &heard) == 0);
    REQUIRE(heard.message.id == 2);
    REQUIRE(ookRx_get(2, &heard) == -ENOENT);

    for (uint32_t i = 10; i < 40; i++) {
        m = remote(i);
        ookRx_add(&m, 50000);
    }
    REQUIRE(ookRx_get(OOK_RX_MAX - 1, &heard) == 0);
    REQUIRE(ookRx_get(OOK_RX_MAX, &heard) == -ENOENT);
    REQUIRE(ookRx_get(0, &heard) == 0);
    REQUIRE(heard.message.id == 39);

    REQUIRE(ookRx_clear() == 0);
    REQUIRE(ookRx_get(0, &heard) == -ENOENT);
    ookRx_close();
}

TEST_CASE("Only fixed codes become presets", "[ook]")
{
    struct ook_remote_profile profile;
    struct ookMessage m = remote(0x12345);

    REQUIRE(ookRx_toRemote(&m, &profile));
    REQUIRE(profile.code == 0x12345);
    REQUIRE(profile.argument == 3);
    REQUIRE(profile.pulse_us == 350);

    for (uint8_t kind = 0; kind < OOK_KIND_NUM; kind++) {
        m.kind = kind;
        REQUIRE(ookRx_toRemote(&m, &profile) == (kind == OOK_KIND_REMOTE));
    }
}

TEST_CASE("Nothing is kept near a rolling code", "[ook]")
{
    std::vector<int16_t> times(OOK_RX_UNKNOWN_TIMES + 50, 500);
    const struct ookTrain frame = { times.data(), times.size() };
    int16_t out[OOK_RX_UNKNOWN_TIMES];
    struct ookMessage m = rolling();

    REQUIRE(ookRx_open() == 0);
    REQUIRE(ookRx_addUnknown(&frame, 1000));
    REQUIRE(ookRx_unknown(0, out, 300) == OOK_RX_UNKNOWN_TIMES);
    REQUIRE(ookRx_unknown(190, out, 300) == 10);
    REQUIRE(ookRx_unknown(1000, out, 300) == 0);

    REQUIRE(ookRx_add(&m, 2000));
    REQUIRE(ookRx_unknown(0, out, 300) == 0);
    REQUIRE_FALSE(ookRx_addUnknown(&frame, 3000));
    REQUIRE(ookRx_unknown(0, out, 300) == 0);
    REQUIRE(ookRx_addUnknown(&frame, 2000 + OOK_RX_NEW_MS));

    // Nor codes that may be a piece of it, before or after
    struct ookHeard heard;
    struct ookMessage piece = remote(7);
    REQUIRE(ookRx_clear() == 0);
    ookRx_add(&piece, 50000);
    ookRx_add(&m, 51000);
    piece = remote(8);
    REQUIRE_FALSE(ookRx_add(&piece, 52000));
    REQUIRE(ookRx_get(0, &heard) == 0);
    REQUIRE(heard.message.kind == OOK_KIND_ROLLING);
    REQUIRE(ookRx_get(1, &heard) == -ENOENT);
    ookRx_close();
}

TEST_CASE("Samples are read while they are asked for", "[ook]")
{
    std::vector<int16_t> block(480);
    int16_t out[1000];
    uint32_t position = 0;
    int16_t next = 0;

    const auto push = [&](uint32_t tick) {
        for (int16_t &sample : block)
            sample = next++;
        ookRx_pushSamples(block.data(), block.size(), tick);
    };

    REQUIRE(ookRx_capture(true, 0) == -EPERM);
    REQUIRE(ookRx_open() == 0);
    push(0);
    REQUIRE(ookRx_read(true, &position, out, 1000, 0) == -ENOENT);

    REQUIRE(ookRx_capture(true, 0) == 0);
    next = 0;
    push(20);
    REQUIRE(ookRx_read(true, &position, out, 100, 20) == 100);
    REQUIRE(position == 0);
    REQUIRE(out[99] == 99);
    position = 400;
    REQUIRE(ookRx_read(true, &position, out, 1000, 20) == 80);
    REQUIRE(out[0] == 400);

    // Read too late: the oldest there is
    for (int i = 0; i < 20; i++)
        push(100);
    position = 480;
    REQUIRE(ookRx_read(true, &position, out, 10, 100) == 10);
    REQUIRE(position == 21 * 480 - OOK_RX_SAMPLES);
    REQUIRE(out[0] == static_cast<int16_t>(position));

    // Nobody reads any more
    push(100 + OOK_RX_CAPTURE_MS + 1);
    REQUIRE(ookRx_read(true, &position, out, 10, 3000) == -ENOENT);
    ookRx_close();
}

TEST_CASE("Host link reads what OOK mode hears", "[ook][hostlink]")
{
    int ret;

    ask({ HOSTLINK_OOK_STATUS }, ret);
    REQUIRE(ret == -EPERM);
    REQUIRE(ookRx_open() == 0);

    struct ookMessage m = remote(0x9A345);
    ookRx_add(&m, 0);
    std::vector<int16_t> times(300, -700);
    const struct ookSignal signal = { 5000, -1200, true };
    ookRx_pushTimes(times.data(), times.size(), &signal);

    auto resp = ask({ HOSTLINK_OOK_STATUS }, ret);
    REQUIRE(ret == 0);
    REQUIRE(resp.size() == 19);
    REQUIRE(getLe16(&resp[0]) == 5000);
    REQUIRE(static_cast<int16_t>(getLe16(&resp[2])) == -1200);
    REQUIRE(resp[4] == 1);
    REQUIRE(resp[5] == 0);
    REQUIRE(resp[6] == 1);
    REQUIRE(getLe32(&resp[7]) == 1);
    REQUIRE(getLe32(&resp[11]) == 300);

    resp = ask({ HOSTLINK_OOK_HEARD, 0 }, ret);
    REQUIRE(ret == 0);
    REQUIRE(getLe32(&resp[8]) == 0x9A345);
    REQUIRE(std::string(resp.begin() + 21, resp.end()) == "EV1527 9A345 3");
    ask({ HOSTLINK_OOK_HEARD, 1 }, ret);
    REQUIRE(ret == -ENOENT);

    resp = ask({ HOSTLINK_OOK_TIMES, 100, 0, 0, 0 }, ret);
    REQUIRE(ret == 0);
    REQUIRE(resp.size() == 4 + 2 * 200);
    REQUIRE(getLe32(&resp[0]) == 100);
    REQUIRE(static_cast<int16_t>(getLe16(&resp[4])) == -700);

    ask({ HOSTLINK_OOK_SAMPLES, 0, 0, 0, 0 }, ret);
    REQUIRE(ret == -ENOENT);
    ask({ HOSTLINK_OOK_START }, ret);
    REQUIRE(ret == 0);
    ask({ HOSTLINK_OOK_SAMPLES, 0, 0, 0, 0 }, ret);
    REQUIRE(ret == 0);
    ask({ HOSTLINK_OOK_STOP }, ret);
    REQUIRE(ret == 0);

    ask({ HOSTLINK_OOK_CLEAR }, ret);
    REQUIRE(ret == 0);
    ask({ HOSTLINK_OOK_HEARD, 0 }, ret);
    REQUIRE(ret == -ENOENT);

    for (const auto &bad :
         std::vector<std::vector<uint8_t>>{ {},
                                            { 8 },
                                            { HOSTLINK_OOK_STATUS, 0 },
                                            { HOSTLINK_OOK_HEARD },
                                            { HOSTLINK_OOK_TIMES, 0, 0 } }) {
        ask(bad, ret);
        REQUIRE(ret == -EINVAL);
    }
    ookRx_close();
}

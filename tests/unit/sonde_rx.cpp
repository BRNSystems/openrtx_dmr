/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/hostlink_sonde.h"
#include "core/sonde_rx.h"
#include "core/utils.h"

static struct rs41_data makeSonde(const unsigned int number)
{
    struct rs41_data data;
    memset(&data, 0, sizeof(data));
    snprintf(data.serial, sizeof(data.serial), "N%07u", number % 10000000);
    data.hasPosition = 1;
    data.latitude = -50950408;
    data.longitude = 9445825;
    data.altitude = 31234;
    data.climb = 512;
    data.speed = 1000;
    return data;
}

static std::string describe(const struct rs41_data &data)
{
    char text[SONDE_RX_COMMENT_SIZE];
    sondeRx_describe(&data, text, sizeof(text));
    return text;
}

TEST_CASE("Sonde described in words", "[sonde]")
{
    struct rs41_data data = makeSonde(1);
    REQUIRE(describe(data) == "31234m +5.1m/s 36km/h");
    data.climb = -39;
    REQUIRE(describe(data) == "31234m -0.3m/s 36km/h");

    // The longest one is not cut
    data.altitude = -1000;
    data.climb = INT16_MIN;
    data.speed = UINT16_MAX;
    REQUIRE(describe(data) == "-1000m -327.6m/s 2359km/h");

    data.hasPosition = 0;
    REQUIRE(describe(data) == "No position");
    data.encrypted = 1;
    REQUIRE(describe(data) == "Encrypted");
}

TEST_CASE("Sonde list keeps the newest", "[sonde]")
{
    struct sondeHeard heard;
    struct rs41_data data = makeSonde(0);

    sondeRx_add(&data, 0); // Without a list: ignored
    REQUIRE(sondeRx_get(0, &heard) == -EPERM);
    REQUIRE(sondeRx_open() == 0);
    REQUIRE(sondeRx_get(0, &heard) == -ENOENT);

    for (uint32_t i = 0; i <= SONDE_RX_MAX; i++) {
        data = makeSonde(i);
        sondeRx_add(&data, i);
    }
    REQUIRE(sondeRx_get(SONDE_RX_MAX, &heard) == -ENOENT);
    REQUIRE(sondeRx_get(SONDE_RX_MAX - 1, &heard) == 0);
    REQUIRE(std::string(heard.data.serial) == "N0000001");

    // Heard again: to the top, once
    data = makeSonde(3);
    data.altitude = 5;
    sondeRx_add(&data, 100);
    REQUIRE(sondeRx_get(0, &heard) == 0);
    REQUIRE(std::string(heard.data.serial) == "N0000003");
    REQUIRE(heard.tick == 100);
    REQUIRE(heard.data.altitude == 5);
    for (size_t i = 1; i < SONDE_RX_MAX; i++) {
        REQUIRE(sondeRx_get(i, &heard) == 0);
        REQUIRE(std::string(heard.data.serial) != "N0000003");
    }

    sondeRx_close();
    REQUIRE(sondeRx_get(0, &heard) == -EPERM);
}

TEST_CASE("Sonde over the host link", "[sonde][hostlink]")
{
    uint8_t resp[HOSTLINK_SONDE_BYTES];
    uint8_t arg[2] = { 0, 0 };
    size_t length = 0;

    REQUIRE(hostlink_sondeCommand(arg, 1, resp, &length) == -EPERM);
    REQUIRE(sondeRx_open() == 0);
    REQUIRE(hostlink_sondeCommand(arg, 2, resp, &length) == -EINVAL);

    const struct rs41_data data = makeSonde(7);
    sondeRx_add(&data, 0);
    REQUIRE(hostlink_sondeCommand(arg, 1, resp, &length) == 0);
    REQUIRE(length == HOSTLINK_SONDE_BYTES);
    REQUIRE(memcmp(resp + 4, "N0000007", 8) == 0);
    REQUIRE(resp[14] == 1);
    REQUIRE((int32_t)getLe32(resp + 17) == -50950408);
    REQUIRE(getLe32(resp + 25) == 31234);
    REQUIRE(getLe32(resp + 35) == 0xFFFFFFFF); // No own position
    REQUIRE(getLe16(resp + 39) == 0xFFFF);

    arg[0] = 1;
    REQUIRE(hostlink_sondeCommand(arg, 1, resp, &length) == -ENOENT);
    sondeRx_close();
}

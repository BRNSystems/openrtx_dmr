/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <pthread.h>

#include "rtx/rtx.h"

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static long long now = 1000;

extern "C" long long __wrap_getTick()
{
    return now;
}

static void run(rtxStatus_t &config, const uint8_t mode)
{
    config.opMode = mode;
    rtx_configure(&config);
    for (int i = 0; i < 5; i++)
        rtx_task();
}

TEST_CASE("A message that waits for the channel does not wait for ever", "[rtx]")
{
    rtxStatus_t config;

    rtx_init(&mutex);
    config = rtx_getCurrentStatus();
    config.txDisable = 1;
    config.rxFrequency = 433450000;
    config.txFrequency = 433450000;

    // One no mode begins with, as M17 while the channel is busy
    rtx_requestSmsTx(SMS_TX_REQUEST_M17);
    run(config, OPMODE_FM);
    REQUIRE(rtx_getCurrentStatus().smsTxRequest == SMS_TX_REQUEST_M17);
    const uint32_t ended = rtx_getCurrentStatus().smsTxGeneration;

    // Dual watch looks at another channel meanwhile
    now += 5000;
    run(config, OPMODE_APRS);
    REQUIRE(rtx_getCurrentStatus().smsTxRequest == SMS_TX_REQUEST_M17);

    SECTION("Later nobody expects it any more")
    {
        now += 25000;
        run(config, OPMODE_APRS);
        REQUIRE(rtx_getCurrentStatus().smsTxGeneration == ended + 1);
    }
    SECTION("Taken back")
    {
        rtx_requestSmsTx(SMS_TX_REQUEST_CANCEL);
        run(config, OPMODE_APRS);
        REQUIRE(rtx_getCurrentStatus().smsTxGeneration == ended);
    }
    REQUIRE(rtx_getCurrentStatus().smsTxRequest == SMS_TX_REQUEST_NONE);
    rtx_terminate();
}

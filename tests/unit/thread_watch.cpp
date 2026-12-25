/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "core/trace.h"

extern "C" bool test_threadStalled(long long now);

static long long tick;

extern "C" long long getTick()
{
    return tick;
}

TEST_CASE("Watchdog tracks stalls and recovery independently", "[trace]")
{
    char report[4096];
    size_t count;

    tick = 0;
    trace_init();
    trace_step(TRACE_UI, 3);
    tick = 2000;
    trace_alive(TRACE_UI);
    trace_alive(TRACE_RTX);
    REQUIRE_FALSE(test_threadStalled(10000));
    REQUIRE(test_threadStalled(12000));
    REQUIRE(test_threadStalled(12001));

    tick = 13000;
    trace_alive(TRACE_UI);
    REQUIRE(test_threadStalled(tick));
    tick = 14000;
    trace_alive(TRACE_RTX);
    REQUIRE_FALSE(test_threadStalled(tick));

    trace_report(report, sizeof(report), 0, &count);
    REQUIRE(std::strstr(report, "ui was in settings") != nullptr);
    const char *stall = std::strstr(report, "ui stalled");
    REQUIRE(stall != nullptr);
    REQUIRE(std::strstr(stall + 1, "ui stalled") == nullptr);
    REQUIRE(std::strstr(report, "ui back at 13000 ms") != nullptr);
    REQUIRE(std::strstr(report, "rtx back at 14000 ms") != nullptr);

    tick = (1LL << 32) + 500;
    trace_alive(TRACE_UI);
    trace_alive(TRACE_RTX);
    REQUIRE_FALSE(test_threadStalled(tick));
    tick += 10000;
    REQUIRE(test_threadStalled(tick));
    trace_alive(TRACE_UI);
    trace_alive(TRACE_RTX);
    REQUIRE_FALSE(test_threadStalled(tick));

    trace_init();
    REQUIRE(trace_lastStep(TRACE_UI) == 0);
    REQUIRE(trace_lastAlive(TRACE_UI) == 0);
    trace_report(report, sizeof(report), 0, &count);
    REQUIRE(std::strstr(report, "ui was in settings") != nullptr);
}

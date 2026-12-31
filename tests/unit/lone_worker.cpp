/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/lone_worker.h"

static constexpr uint32_t SECOND = 1000;
static constexpr uint32_t MINUTE = 60 * SECOND;

static uint8_t at(struct loneWorker *w, const uint32_t now)
{
    return loneWorker_update(w, LONE_TIME_5M, LONE_ANSWER_1M, now);
}

static uint32_t left(const struct loneWorker *w, const uint32_t now)
{
    return loneWorker_left(w, LONE_TIME_5M, LONE_ANSWER_1M, now);
}

TEST_CASE("Lone worker timer is off without a time", "[lone]")
{
    struct loneWorker w = {};

    REQUIRE(loneWorker_update(&w, LONE_TIME_OFF, 0, 0) == LONE_OFF);
    REQUIRE(loneWorker_update(&w, LONE_TIME_NUM, 0, 90 * MINUTE) == LONE_OFF);
    REQUIRE(left(&w, 0) == 0);
}

TEST_CASE("Lone worker is asked, warned, and then the alarm", "[lone]")
{
    // The tick wraps in between
    const uint32_t start = UINT32_MAX - MINUTE;
    struct loneWorker w = {};

    REQUIRE(at(&w, start) == LONE_WAIT);
    REQUIRE(left(&w, start) == 300);
    REQUIRE(at(&w, start + 5 * MINUTE - 1) == LONE_WAIT);
    REQUIRE(left(&w, start + 5 * MINUTE - 1) == 1);
    REQUIRE(at(&w, start + 5 * MINUTE) == LONE_ASK);
    REQUIRE(left(&w, start + 5 * MINUTE) == 60);
    REQUIRE(at(&w, start + 6 * MINUTE) == LONE_COUNT);
    REQUIRE(left(&w, start + 6 * MINUTE + 10 * SECOND) == 20);
    REQUIRE(at(&w, start + 6 * MINUTE + 29 * SECOND) == LONE_COUNT);
    REQUIRE(at(&w, start + 6 * MINUTE + 30 * SECOND) == LONE_ALARM);
    REQUIRE(left(&w, start + 7 * MINUTE) == 0);

    // It stays, whatever the time
    REQUIRE(at(&w, start + 500 * MINUTE) == LONE_ALARM);
    loneWorker_alive(&w, start + 500 * MINUTE);
    REQUIRE(at(&w, start + 500 * MINUTE) == LONE_WAIT);
}

TEST_CASE("Lone worker: a sign of life starts again", "[lone]")
{
    struct loneWorker w = {};

    at(&w, 0);
    REQUIRE(at(&w, 5 * MINUTE) == LONE_ASK);
    loneWorker_alive(&w, 5 * MINUTE);
    REQUIRE(at(&w, 9 * MINUTE) == LONE_WAIT);
    REQUIRE(at(&w, 10 * MINUTE) == LONE_ASK);
}

TEST_CASE("Lone worker: no phase is left out", "[lone]")
{
    struct loneWorker w = {};

    // An hour is made five minutes after fifty of them
    loneWorker_update(&w, LONE_TIME_1H, LONE_ANSWER_1M, 0);
    REQUIRE(at(&w, 50 * MINUTE) == LONE_ASK);
    REQUIRE(at(&w, 50 * MINUTE + SECOND) == LONE_ASK);
    REQUIRE(left(&w, 50 * MINUTE) == 60);
    REQUIRE(at(&w, 51 * MINUTE) == LONE_COUNT);
    REQUIRE(left(&w, 51 * MINUTE) == 30);

    // The timer switched on starts from there
    loneWorker_update(&w, LONE_TIME_OFF, 0, 60 * MINUTE);
    REQUIRE(at(&w, 500 * MINUTE) == LONE_WAIT);
}

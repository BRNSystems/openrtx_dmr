/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "protocols/M17/SpeedControl.hpp"

using namespace M17;

static constexpr uint32_t ID = 2308094;
static constexpr size_t FRAMES = 8;
static constexpr long long PACKET_MS = 1000;

/**
 * Send packets over a channel that passes some speeds whole, others not.
 *
 * @param control: the control.
 * @param now: time, advanced.
 * @param passes: for each speed.
 * @param packets: how many.
 * @return packets that went at a speed that does not pass.
 */
static int run(SpeedControl &control, long long &now,
               const std::vector<bool> &passes, const int packets)
{
    int failed = 0;
    for (int i = 0; i < packets; i++) {
        now += PACKET_MS;
        const enum m17Speed speed = control.pick(ID, now);
        const bool good = passes[speed];
        failed += good ? 0 : 1;
        control.report(ID, speed, FRAMES, good ? 0 : FRAMES, now);
    }
    return failed;
}

TEST_CASE("The fastest speed that passes is found and kept", "[m17][speed]")
{
    for (size_t best = 0; best < M17_SPEED_NUM; best++) {
        CAPTURE(best);
        SpeedControl control;
        long long now = 1000000;
        std::vector<bool> passes(M17_SPEED_NUM);
        for (size_t i = 0; i <= best; i++)
            passes[i] = true;

        run(control, now, passes, 30);
        REQUIRE(control.settled(ID, now) == best);
        // Then faster ones are tried only now and then
        REQUIRE(run(control, now, passes, 200) <= 10);
        REQUIRE(control.settled(ID, now) == best);
    }
}

TEST_CASE("Speeds a radio does not pass are left out", "[m17][speed]")
{
    // Eight levels fail: 2x, 4x and 5x
    const std::vector<bool> passes = { true, true,  false, true,
                                       true, false, false };
    SpeedControl control;
    long long now = 1000000;

    run(control, now, passes, 40);
    REQUIRE(control.settled(ID, now) == M17_SPEED_12000_4);
}

TEST_CASE("The speed goes down with the signal", "[m17][speed]")
{
    const std::vector<bool> all(M17_SPEED_NUM, true);
    std::vector<bool> weak(M17_SPEED_NUM, false);
    weak[M17_SPEED_NORMAL] = true;
    SpeedControl control;
    long long now = 1000000;

    run(control, now, all, 30);
    REQUIRE(control.settled(ID, now) == M17_SPEED_12000_8);

    // Nothing arrives: at once to the safe one
    REQUIRE(run(control, now, weak, 1) == 1);
    REQUIRE(control.pick(ID, now) == M17_SPEED_NORMAL);

    // Some frames lost: one step
    run(control, now, all, 60);
    REQUIRE(control.settled(ID, now) == M17_SPEED_12000_8);
    control.report(ID, M17_SPEED_12000_8, FRAMES, FRAMES / 2, now);
    REQUIRE(control.pick(ID, now) == M17_SPEED_9600_8);
}

TEST_CASE("Nothing is assumed of unknown or silent radios", "[m17][speed]")
{
    const std::vector<bool> all(M17_SPEED_NUM, true);
    SpeedControl control;
    long long now = 1000000;

    REQUIRE(control.settled(ID, now) == M17_SPEED_NORMAL);
    REQUIRE(control.settled(0, 0) == M17_SPEED_NORMAL);
    run(control, now, all, 30);

    // Others do not push out the one in use
    for (uint32_t other = 1; other < 10; other++) {
        REQUIRE(control.pick(other, now + other) == M17_SPEED_NORMAL);
        run(control, now, all, 1);
    }
    REQUIRE(control.settled(ID, now) == M17_SPEED_12000_8);

    now += 120000;
    REQUIRE(control.settled(ID, now) == M17_SPEED_NORMAL);
    REQUIRE(control.pick(ID, now) == M17_SPEED_NORMAL);
}

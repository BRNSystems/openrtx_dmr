/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "drivers/audio/C6000_halves.hpp"

static constexpr uint32_t EVENT_MS = 32;

TEST_CASE("C6000 halves: the half whose last sample changed is new",
          "[c6000][fmrx]")
{
    C6000Halves halves;
    halves.reset(0, 0x1111, 0x2222);

    REQUIRE(halves.update(EVENT_MS, 0x1234, 0x2222) == 0);
    REQUIRE(halves.update(2 * EVENT_MS, 0x1234, 0x0042) == 1);
    REQUIRE(halves.update(3 * EVENT_MS, 0x8000, 0x0042) == 0);

    // A half filled twice in a row (a missed event on the other one)
    REQUIRE(halves.update(4 * EVENT_MS, 0x7FFF, 0x0042) == 0);
}

TEST_CASE("C6000 halves: unchanged or both changed alternate",
          "[c6000][fmrx]")
{
    C6000Halves halves;
    halves.reset(0, 0, 0);

    // Silence: no last sample changes
    REQUIRE(halves.update(EVENT_MS, 0, 0) == 0);
    REQUIRE(halves.update(2 * EVENT_MS, 0, 0) == 1);
    REQUIRE(halves.update(3 * EVENT_MS, 0, 0) == 0);

    // Both changed since the last event
    REQUIRE(halves.update(4 * EVENT_MS, 5, 6) == 1);
    REQUIRE(halves.update(5 * EVENT_MS, 5, 7) == 1);
}

TEST_CASE("C6000 halves: stall after 200 ms without an event",
          "[c6000][fmrx]")
{
    C6000Halves halves;
    halves.reset(1000, 0, 0);

    REQUIRE_FALSE(halves.stalled(1000 + C6000Halves::STALL_MS));
    halves.update(1032, 1, 0);
    REQUIRE_FALSE(halves.stalled(1032 + C6000Halves::STALL_MS));
    REQUIRE(halves.stalled(1033 + C6000Halves::STALL_MS));

    // Reported once per period
    REQUIRE_FALSE(halves.stalled(1034 + C6000Halves::STALL_MS));
    REQUIRE(halves.stalled(1034 + (2 * C6000Halves::STALL_MS)));
}

TEST_CASE("C6000 halves: stall time from the settings", "[c6000][fmrx]")
{
    C6000Halves halves;
    halves.setStallTime(100);
    halves.reset(1000, 0, 0);

    REQUIRE_FALSE(halves.stalled(1100));
    REQUIRE(halves.stalled(1101));

    // Kept for the next session
    halves.reset(2000, 0, 0);
    REQUIRE_FALSE(halves.stalled(2100));
    REQUIRE(halves.stalled(2101));
}

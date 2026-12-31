/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/idle_off.h"
#include "core/settings.h"

static constexpr uint32_t MINUTE = 60000;

TEST_CASE("The radio stays on as delivered", "[idle]")
{
    struct idleWatch watch = {};

    REQUIRE(default_settings.idleOff == IDLE_OFF_NEVER);
    REQUIRE(idleOff_update(&watch, IDLE_OFF_NEVER, false, 100, 900 * MINUTE)
            == IDLE_NOTHING);
    // Switched on, the time starts then
    REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 100, 905 * MINUTE)
            == IDLE_NOTHING);
}

TEST_CASE("An idle radio goes off after a notice", "[idle]")
{
    // The tick wraps on the way
    static constexpr uint32_t START = 0U - (5 * MINUTE);
    struct idleWatch watch = { START, 100 };

    REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 100,
                           START + (9 * MINUTE) - 1)
            == IDLE_NOTHING);
    REQUIRE(
        idleOff_update(&watch, IDLE_OFF_10M, false, 100, START + (9 * MINUTE))
        == IDLE_NOTICE);

    SECTION("nobody comes")
    {
        REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 100,
                               START + (10 * MINUTE))
                == IDLE_POWER_OFF);
    }

    SECTION("a key keeps it on")
    {
        REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, true, 100,
                               START + (9 * MINUTE) + 1)
                == IDLE_NOTHING);
        REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 100,
                               START + (18 * MINUTE))
                == IDLE_NOTHING);
    }

    SECTION("the volume knob too, not its noise")
    {
        REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 104,
                               START + (9 * MINUTE) + 1)
                == IDLE_NOTICE);
        REQUIRE(idleOff_update(&watch, IDLE_OFF_10M, false, 80,
                               START + (9 * MINUTE) + 2)
                == IDLE_NOTHING);
    }
}

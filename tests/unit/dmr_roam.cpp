/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "core/dmr_roam.h"

static constexpr int SILENT = -200;

/**
 * Run a round over repeaters heard with the given levels.
 */
static int roam(const std::vector<int> &levels, const bool wake,
                std::vector<int> *visited)
{
    struct dmrRoam r;
    dmrRoam_start(&r, levels.size(), 90, 360, wake, 5000);
    visited->push_back(r.position);

    for (uint32_t now = 5000; now < 100000; now += 20) {
        const int level = levels[r.position];
        // For the first 60 ms the repeater before is still heard
        const bool stale = (now - r.tunedAt) < 60;
        const uint8_t action = dmrRoam_look(
            &r, now, stale || (level != SILENT), stale ? -40 : level);
        if (action == DMR_ROAM_END)
            return r.best;
        if (action == DMR_ROAM_TUNE)
            visited->push_back(r.position);
    }

    return -1;
}

TEST_CASE("Roaming stays on the strongest repeater heard", "[dmr][roam]")
{
    std::vector<int> visited;

    REQUIRE(roam({ SILENT, -110, -80, -95 }, false, &visited) == 2);
    REQUIRE(visited == std::vector<int>{ 1, 2, 3 });
    REQUIRE(roam({ SILENT, SILENT, SILENT }, false, &visited) == 0);
    REQUIRE(roam({ SILENT, SILENT, -120 }, false, &visited) == 2);
}

TEST_CASE("Roaming with wake-up stays while the repeater answers",
          "[dmr][roam]")
{
    std::vector<int> visited;

    REQUIRE(roam({ -115, -60 }, true, &visited) == 0);
    REQUIRE(visited == std::vector<int>{ 0 });
    visited.clear();
    REQUIRE(roam({ SILENT, -60 }, true, &visited) == 1);
    REQUIRE(visited == std::vector<int>{ 0, 1 });
}

TEST_CASE("Roaming times", "[dmr][roam]")
{
    REQUIRE(dmrRoam_limit(DMR_ROAM_OFF, true) == 0);
    REQUIRE(dmrRoam_limit(DMR_ROAM_NUM, false) == 0);
    REQUIRE(dmrRoam_limit(DMR_ROAM_10S, false) == 10000);
    REQUIRE(dmrRoam_limit(DMR_ROAM_10S, true) == 60000);
    REQUIRE(dmrRoam_limit(DMR_ROAM_10M, true) == 600000);
}

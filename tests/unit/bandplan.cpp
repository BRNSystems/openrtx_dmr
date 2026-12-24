/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/bandplan.h"

static constexpr uint32_t KHZ = 1000;

TEST_CASE("Band plan: Region 1 sub-band edges", "[bandplan]")
{
    const uint8_t r = BANDPLAN_REGION_1;

    REQUIRE(bandplan_shift(145575 * KHZ - 1, r) == 0);
    REQUIRE(bandplan_shift(145575 * KHZ, r) == -600 * 1000);
    REQUIRE(bandplan_shift(145787500, r) == -600 * 1000);
    REQUIRE(bandplan_shift(145800 * KHZ, r) == 0);
    REQUIRE(bandplan_shift(438650 * KHZ, r) == -7600 * 1000);
    REQUIRE(bandplan_shift(439425 * KHZ - 1, r) == -7600 * 1000);
    REQUIRE(bandplan_shift(439425 * KHZ, r) == 0);
    REQUIRE(bandplan_shift(433500 * KHZ, r) == 0);
}

TEST_CASE("Band plan: Region 2 split at 147 MHz", "[bandplan]")
{
    const uint8_t r = BANDPLAN_REGION_2;

    REQUIRE(bandplan_shift(145200 * KHZ, r) == -600 * 1000);
    REQUIRE(bandplan_shift(146520 * KHZ, r) == 0);
    REQUIRE(bandplan_shift(146940 * KHZ, r) == -600 * 1000);
    REQUIRE(bandplan_shift(147000 * KHZ, r) == 600 * 1000);
    REQUIRE(bandplan_shift(147390 * KHZ, r) == 600 * 1000);
    REQUIRE(bandplan_shift(147400 * KHZ, r) == 0);
    REQUIRE(bandplan_shift(147990 * KHZ, r) == -600 * 1000);
    REQUIRE(bandplan_shift(444000 * KHZ, r) == 5000 * 1000);
    REQUIRE(bandplan_shift(449975 * KHZ, r) == -5000 * 1000);
    REQUIRE(bandplan_shift(446000 * KHZ, r) == 0);
}

TEST_CASE("Band plan: Region 3 and unknown regions", "[bandplan]")
{
    const uint8_t r = BANDPLAN_REGION_3;

    REQUIRE(bandplan_shift(146625 * KHZ, r) == -600 * 1000);
    REQUIRE(bandplan_shift(147000 * KHZ, r) == 0);
    REQUIRE(bandplan_shift(147025 * KHZ, r) == 600 * 1000);
    REQUIRE(bandplan_shift(439000 * KHZ, r) == -5000 * 1000);
    REQUIRE(bandplan_shift(145600 * KHZ, r) == 0);

    REQUIRE(bandplan_shift(145600 * KHZ, BANDPLAN_REGIONS) == 0);
    REQUIRE(bandplan_offset(145600 * KHZ, BANDPLAN_REGIONS) == 0);
}

TEST_CASE("Band plan: usual offsets per band", "[bandplan]")
{
    REQUIRE(bandplan_offset(144000 * KHZ, BANDPLAN_REGION_1) == 600 * KHZ);
    REQUIRE(bandplan_offset(148000 * KHZ, BANDPLAN_REGION_2) == 0);
    REQUIRE(bandplan_offset(433000 * KHZ, BANDPLAN_REGION_1) == 7600 * KHZ);
    REQUIRE(bandplan_offset(433000 * KHZ, BANDPLAN_REGION_2) == 5000 * KHZ);
    REQUIRE(bandplan_offset(433000 * KHZ, BANDPLAN_REGION_3) == 5000 * KHZ);
    REQUIRE(bandplan_offset(136000 * KHZ, BANDPLAN_REGION_1) == 0);
    REQUIRE(bandplan_offset(470000 * KHZ, BANDPLAN_REGION_1) == 0);
}

TEST_CASE("Band plan: directions and stepping", "[bandplan]")
{
    const uint32_t rx = 145600 * KHZ;

    REQUIRE(bandplan_direction(rx, rx) == SHIFT_SIMPLEX);
    REQUIRE(bandplan_direction(rx, rx + 1) == SHIFT_PLUS);
    REQUIRE(bandplan_direction(rx, rx - 1) == SHIFT_MINUS);

    REQUIRE(bandplan_nextDirection(SHIFT_SIMPLEX) == SHIFT_PLUS);
    REQUIRE(bandplan_nextDirection(SHIFT_PLUS) == SHIFT_MINUS);
    REQUIRE(bandplan_nextDirection(SHIFT_MINUS) == SHIFT_SIMPLEX);

    REQUIRE(bandplan_txFrequency(rx, SHIFT_SIMPLEX, 600 * KHZ) == rx);
    REQUIRE(bandplan_txFrequency(rx, SHIFT_PLUS, 600 * KHZ) == 146200 * KHZ);
    REQUIRE(bandplan_txFrequency(rx, SHIFT_MINUS, 600 * KHZ) == 145000 * KHZ);
}

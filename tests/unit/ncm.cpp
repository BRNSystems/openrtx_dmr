/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <random>
#include <vector>

#include "core/ncm.h"

/// The structures as NCM 1.0 lays them out, written out by hand.
static const std::vector<uint8_t> twoFrames = {
    'N', 'C', 'M', 'H', 12, 0, 7, 0, 44, 0, 12, 0, // Block header
    'N', 'C', 'M', '0', 20, 0, 0, 0,               // Table header
    32,  0,   5,   0,   40, 0, 4, 0, 0,  0, 0,  0, // Entries
    1,   2,   3,   4,   5,  0, 0, 0,               // First frame, padded
    6,   7,   8,   9,                              // Second frame
};

TEST_CASE("NCM block with two frames", "[ncm]")
{
    struct ncmReader reader;
    size_t len = 0;

    REQUIRE(ncm_open(&reader, twoFrames.data(), twoFrames.size()));
    REQUIRE(ncm_next(&reader, &len) == (twoFrames.data() + 32));
    REQUIRE(len == 5);
    REQUIRE(ncm_next(&reader, &len) == (twoFrames.data() + 40));
    REQUIRE(len == 4);
    REQUIRE(ncm_next(&reader, &len) == nullptr);
    REQUIRE(ncm_next(&reader, &len) == nullptr);
}

TEST_CASE("NCM block built and read back", "[ncm]")
{
    uint8_t block[NCM_BLOCK_MAX];
    memset(block, 0xAA, sizeof(block));
    const size_t total = ncm_close(block, 1514, 0x1234);

    REQUIRE(total == (NCM_FRAME_OFFSET + 1514));
    REQUIRE(block[6] == 0x34);
    REQUIRE(block[7] == 0x12);

    struct ncmReader reader;
    size_t len = 0;
    REQUIRE(ncm_open(&reader, block, total));
    REQUIRE(ncm_next(&reader, &len) == (block + NCM_FRAME_OFFSET));
    REQUIRE(len == 1514);
    REQUIRE(ncm_next(&reader, &len) == nullptr);
}

TEST_CASE("NCM block that is not valid reads as empty", "[ncm]")
{
    struct ncmReader reader;
    size_t len;
    std::vector<uint8_t> block = twoFrames;

    SECTION("signature")
    {
        block[0] = 'X';
    }
    SECTION("longer than the transfer")
    {
        block[8] = 45;
    }
    SECTION("table outside")
    {
        block[10] = 40;
    }
    SECTION("table signature")
    {
        block[15] = '1';
    }
    SECTION("table length")
    {
        block[16] = 200;
    }
    SECTION("cut short")
    {
        block.resize(11);
    }

    REQUIRE(ncm_open(&reader, block.data(), block.size()) == false);
    REQUIRE(ncm_next(&reader, &len) == nullptr);
}

TEST_CASE("NCM block with a frame outside skips it", "[ncm]")
{
    std::vector<uint8_t> block = twoFrames;
    struct ncmReader reader;
    size_t len;

    block[22] = 200;
    REQUIRE(ncm_open(&reader, block.data(), block.size()));
    REQUIRE(ncm_next(&reader, &len) == (block.data() + 40));
    REQUIRE(ncm_next(&reader, &len) == nullptr);
}

TEST_CASE("NCM reader ends and stays inside on any damage", "[ncm]")
{
    std::mt19937 rng(1);

    for (int run = 0; run < 50000; run++) {
        std::vector<uint8_t> block = twoFrames;
        for (int i = 0; i < 3; i++)
            block[4 + (rng() % 28)] = rng() % 48;

        // A table that names itself as the next one must not loop
        if ((run % 4) == 0)
            block[18] = 12;

        struct ncmReader reader;
        size_t len;
        int frames = 0;
        ncm_open(&reader, block.data(), block.size());
        while (const uint8_t *frame = ncm_next(&reader, &len)) {
            REQUIRE(frame >= block.data());
            REQUIRE((frame + len) <= (block.data() + block.size()));
            REQUIRE(++frames < 100);
        }
    }
}

TEST_CASE("NCM parameters", "[ncm]")
{
    static const uint8_t expected[NCM_PARAMETER_BYTES] = {
        28, 0, 1, 0, 0, 8, 0, 0, 4, 0, 0, 0, 4, 0,
        0,  0, 0, 8, 0, 0, 4, 0, 0, 0, 4, 0, 0, 0,
    };
    uint8_t out[NCM_PARAMETER_BYTES];

    ncm_parameters(out);
    REQUIRE(memcmp(out, expected, sizeof(out)) == 0);
}

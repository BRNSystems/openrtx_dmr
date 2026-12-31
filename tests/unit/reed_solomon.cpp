/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cerrno>
#include <cstdint>
#include <random>

#include "core/reed_solomon.h"

/*
 * Header and payload of the I-frame example of the IL2P specification, draft
 * v0.6: roots from 0.
 */
static constexpr std::array<uint8_t, 15> IL2P_HEADER = {
    0x26, 0x13, 0x6D, 0x02, 0x8C, 0xFE, 0xFB, 0xE8,
    0xAA, 0x94, 0x2D, 0x6A, 0x34, 0x43, 0x35,
};
static constexpr std::array<uint8_t, 25> IL2P_PAYLOAD = {
    0x3C, 0x69, 0x9F, 0x0C, 0x75, 0x5A, 0x38, 0xA1, 0x7F,
    0xA5, 0xDA, 0xD8, 0xF6, 0xEA, 0x57, 0x37, 0x3D, 0xB1,
    0x2A, 0xB0, 0xDE, 0x44, 0xA8, 0x20, 0xD0,
};

TEST_CASE("Reed-Solomon parity of the IL2P examples", "[rs]")
{
    std::array<uint8_t, 16> parity;

    rs_encode(IL2P_HEADER.data(), 13, parity.data(), 2, 0, 0);
    REQUIRE(parity[0] == IL2P_HEADER[13]);
    REQUIRE(parity[1] == IL2P_HEADER[14]);

    rs_encode(IL2P_PAYLOAD.data(), 9, parity.data(), 16, 0, 0);
    for (size_t i = 0; i < parity.size(); i++)
        REQUIRE(parity[i] == IL2P_PAYLOAD[9 + i]);
}

TEST_CASE("Reed-Solomon corrects up to half the parity", "[rs]")
{
    std::mt19937 random(1);

    for (size_t parity : { 2, 16, 24, 32, 64 }) {
        for (size_t length : { parity + 1, (size_t)100, (size_t)255 }) {
            for (uint8_t root : { 0, 1 }) {
                // A gap before the parity only in the short blocks
                const size_t gap = root * (RS_BLOCK_MAX - length);
                for (size_t errors = 0; errors <= (parity / 2); errors++) {
                    std::array<uint8_t, RS_BLOCK_MAX> block;
                    for (auto &byte : block)
                        byte = (uint8_t)random();
                    rs_encode(block.data(), length - parity,
                              &block[length - parity], parity, root, gap);

                    auto received = block;
                    size_t spoiled = 0;
                    while (spoiled < errors) {
                        const size_t at = random() % length;
                        if (received[at] != block[at])
                            continue;
                        received[at] ^= (uint8_t)((random() % 255) + 1);
                        spoiled++;
                    }

                    REQUIRE(rs_decode(received.data(), length, parity, root,
                                      gap)
                            == (int)errors);
                    REQUIRE(received == block);
                }
            }
        }
    }
}

TEST_CASE("Reed-Solomon refuses noise and leaves it unchanged", "[rs]")
{
    std::mt19937 random(2);
    int accepted = 0;

    for (int run = 0; run < 2000; run++) {
        std::array<uint8_t, RS_BLOCK_MAX> block;
        for (auto &byte : block)
            byte = (uint8_t)random();
        const auto before = block;
        const int result = rs_decode(block.data(), block.size(), 32, 1, 0);
        if (result < 0)
            REQUIRE(block == before);
        else
            accepted++;
    }
    REQUIRE(accepted == 0);

    uint8_t small[8] = {};
    REQUIRE(rs_decode(small, sizeof(small), 8, 0, 0) == -EINVAL);
    REQUIRE(rs_decode(small, sizeof(small), 0, 0, 0) == -EINVAL);
}

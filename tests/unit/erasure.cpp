/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <random>
#include <vector>

#include "core/erasure.h"

static constexpr size_t LEN = 24;

/// Pieces of a block, then its spare ones.
static std::vector<std::vector<uint8_t>> makeBlock(const size_t count,
                                                   std::mt19937 &rng)
{
    std::vector<std::vector<uint8_t>> all(count + ERASURE_SPARES_MAX,
                                          std::vector<uint8_t>(LEN));
    for (size_t i = 0; i < count; i++) {
        for (uint8_t &byte : all[i])
            byte = rng();
        for (size_t s = 0; s < ERASURE_SPARES_MAX; s++)
            erasure_add(all[count + s].data(), s, all[i].data(), i, LEN);
    }
    return all;
}

TEST_CASE("A block is whole again from any of its pieces", "[erasure]")
{
    std::mt19937 rng(1);

    for (int run = 0; run < 3000; run++) {
        const size_t count = 1 + (rng() % ERASURE_PIECES_MAX);
        const std::vector<std::vector<uint8_t>> all = makeBlock(count, rng);
        std::vector<size_t> order(all.size());
        for (size_t i = 0; i < order.size(); i++)
            order[i] = i;
        std::shuffle(order.begin(), order.end(), rng);

        // On the heap and just as long as needed, for the address sanitizer
        std::vector<uint8_t> data(count * LEN);
        struct erasureBlock block;
        erasure_begin(&block, data.data(), count, LEN);
        for (size_t i = 0; i < count; i++) {
            REQUIRE_FALSE(erasure_solve(&block));
            const uint8_t *piece = all[order[i]].data();
            REQUIRE(erasure_receive(&block, order[i], piece)
                    == ((i + 1) == count));
            // Twice does no harm, and does not count
            REQUIRE(erasure_receive(&block, order[i], piece)
                    == ((i + 1) == count));
        }

        REQUIRE(erasure_solve(&block));
        for (size_t i = 0; i < count; i++)
            REQUIRE(std::equal(all[i].begin(), all[i].end(),
                               data.begin() + (i * LEN)));
        REQUIRE(erasure_solve(&block));
    }
}

TEST_CASE("Spare pieces that do not exist are ignored", "[erasure]")
{
    std::vector<uint8_t> data(2 * LEN);
    const std::vector<uint8_t> piece(LEN);
    struct erasureBlock block;
    erasure_begin(&block, data.data(), 2, LEN);
    REQUIRE_FALSE(
        erasure_receive(&block, 2 + ERASURE_SPARES_MAX, piece.data()));
    REQUIRE_FALSE(erasure_receive(&block, 1000, piece.data()));
    REQUIRE(block.there == 0);
}

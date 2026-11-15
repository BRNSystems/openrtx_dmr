/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <array>
#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/sstv.h"

TEST_CASE("Martin M1 encoder emits its 1900 Hz VIS leader", "[sstv]")
{
    constexpr size_t IMAGE_BYTES = 2U * 3U;
    const std::array<uint8_t, IMAGE_BYTES> image = {255U, 0U, 0U,
                                                    0U, 255U, 0U};
    std::array<int16_t, 4800U> samples;
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init(&encoder, image.data(), 2U, 1U, 48000U));
    REQUIRE(sstv_encoder_generate(&encoder, samples.data(), samples.size()) ==
            samples.size());

    size_t risingCrossings = 0U;
    for (size_t i = 1U; i < samples.size(); i++)
        if ((samples[i - 1U] <= 0) && (samples[i] > 0))
            risingCrossings++;
    REQUIRE(risingCrossings == 190U);
    REQUIRE(sstv_encoder_active(&encoder));
}

TEST_CASE("Martin M1 encoder validates source geometry and rate", "[sstv]")
{
    const uint8_t pixel[] = {0U, 0U, 0U};
    struct sstv_encoder encoder;

    REQUIRE_FALSE(sstv_encoder_init(&encoder, pixel, 0U, 1U, 48000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, pixel, 1U, 1U, 7000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, pixel, 321U, 1U, 48000U));
}

TEST_CASE("Martin M1 header ends at the first line sync", "[sstv]")
{
    constexpr size_t IMAGE_BYTES = 2U * 3U;
    constexpr size_t HEADER_SAMPLES = 43680U;
    const std::array<uint8_t, IMAGE_BYTES> image = {255U, 0U, 0U,
                                                    0U, 255U, 0U};
    std::array<int16_t, 1024U> samples;
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init(&encoder, image.data(), 2U, 1U, 48000U));
    size_t skipped = 0U;
    while (skipped < HEADER_SAMPLES) {
        const size_t requested = std::min(samples.size(),
                                          HEADER_SAMPLES - skipped);
        skipped += sstv_encoder_generate(&encoder, samples.data(), requested);
    }

    REQUIRE(sstv_encoder_generate(&encoder, samples.data(), 200U) == 200U);
    size_t risingCrossings = 0U;
    for (size_t i = 1U; i < 200U; i++)
        if ((samples[i - 1U] <= 0) && (samples[i] > 0))
            risingCrossings++;
    REQUIRE(risingCrossings == 5U);
}
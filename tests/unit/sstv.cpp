/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <array>
#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/sstv.h"

/* Reads a packed 0xRRGGBB image whose width is passed through ctx. */
struct testImage
{
    const uint32_t *pixels;
    uint16_t width;
};

static uint32_t readPixel(void *ctx, uint16_t x, uint16_t y)
{
    const struct testImage *image = static_cast<struct testImage *>(ctx);
    return image->pixels[y * image->width + x];
}

TEST_CASE("Martin M1 encoder emits its 1900 Hz VIS leader", "[sstv]")
{
    const uint32_t pixels[] = {0xFF0000U, 0x00FF00U};
    struct testImage image = {pixels, 2U};
    std::array<int16_t, 4800U> samples;
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init(&encoder, readPixel, &image, 2U, 1U, 48000U));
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
    const uint32_t pixel[] = {0U};
    struct testImage image = {pixel, 1U};
    struct sstv_encoder encoder;

    REQUIRE_FALSE(sstv_encoder_init(&encoder, readPixel, &image, 0U, 1U,
                                    48000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, readPixel, &image, 1U, 1U,
                                    7000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, readPixel, &image, 321U, 1U,
                                    48000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, nullptr, &image, 1U, 1U,
                                    48000U));
}

TEST_CASE("Martin M1 header ends at the first line sync", "[sstv]")
{
    constexpr size_t HEADER_SAMPLES = 43680U;
    const uint32_t pixels[] = {0xFF0000U, 0x00FF00U};
    struct testImage image = {pixels, 2U};
    std::array<int16_t, 1024U> samples;
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init(&encoder, readPixel, &image, 2U, 1U, 48000U));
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

TEST_CASE("Martin M1 transmission has the nominal length", "[sstv]")
{
    // 910 ms header, then 256 lines of 446.446 ms: sync, four porches and
    // three colour scans. A wrong line length slants the received image.
    constexpr uint64_t HEADER_US = 910000U;
    constexpr uint64_t LINE_US = 4862U + 4U * 572U + 3U * 146432U;
    constexpr uint64_t TOTAL_US = HEADER_US + 256U * LINE_US;
    const uint32_t pixel[] = {0U};
    struct testImage image = {pixel, 1U};
    std::array<int16_t, 4096U> samples;
    struct sstv_encoder encoder;

    for (const uint32_t rate : {8000U, 44100U, 48000U}) {
        REQUIRE(sstv_encoder_init(&encoder, readPixel, &image, 1U, 1U, rate));
        uint64_t total = 0U;
        while (sstv_encoder_active(&encoder))
            total += sstv_encoder_generate(&encoder, samples.data(),
                                           samples.size());
        REQUIRE(total == (TOTAL_US * rate + 500000U) / 1000000U);
    }
}

TEST_CASE("Compact color bars match full source image", "[sstv]")
{
    const uint32_t bars[] = {
        0xFFFFFFU, 0xFFFF00U, 0x00FFFFU, 0x00FF00U,
        0xFF00FFU, 0xFF0000U, 0x0000FFU, 0x000000U,
    };
    static std::array<uint32_t, 160U * 128U> pixels;
    for (size_t row = 0U; row < 128U; row++)
        for (size_t column = 0U; column < 160U; column++)
            pixels[row * 160U + column] = bars[column / 20U];

    struct testImage compactImage = {bars, 8U};
    struct testImage fullImage = {pixels.data(), 160U};
    struct sstv_encoder compact;
    struct sstv_encoder full;
    REQUIRE(sstv_encoder_init(&compact, readPixel, &compactImage, 8U, 1U,
                              8000U));
    REQUIRE(sstv_encoder_init(&full, readPixel, &fullImage, 160U, 128U,
                              8000U));
    std::array<int16_t, 512U> compactSamples;
    std::array<int16_t, 512U> fullSamples;
    while (sstv_encoder_active(&compact)) {
        const size_t count = sstv_encoder_generate(
            &compact, compactSamples.data(), compactSamples.size());
        REQUIRE(sstv_encoder_generate(&full, fullSamples.data(),
                                      fullSamples.size()) == count);
        REQUIRE(std::equal(compactSamples.begin(),
                           compactSamples.begin() + count,
                           fullSamples.begin()));
    }
    REQUIRE_FALSE(sstv_encoder_active(&full));
}

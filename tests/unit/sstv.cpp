/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/sstv.h"

/* Reads a packed 0xRRGGBB image whose width is passed through ctx. */
struct testImage {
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
    const uint32_t pixels[] = { 0xFF0000U, 0x00FF00U };
    struct testImage image = { pixels, 2U };
    std::array<int16_t, 4800U> samples;
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init(&encoder, readPixel, &image, 2U, 1U, 48000U));
    REQUIRE(sstv_encoder_generate(&encoder, samples.data(), samples.size())
            == samples.size());

    size_t risingCrossings = 0U;
    for (size_t i = 1U; i < samples.size(); i++)
        if ((samples[i - 1U] <= 0) && (samples[i] > 0))
            risingCrossings++;
    REQUIRE(risingCrossings == 190U);
    REQUIRE(sstv_encoder_active(&encoder));
    sstv_encoder_terminate(&encoder);
}

TEST_CASE("Martin M1 encoder validates source geometry and rate", "[sstv]")
{
    const uint32_t pixel[] = { 0U };
    struct testImage image = { pixel, 1U };
    struct sstv_encoder encoder;

    REQUIRE_FALSE(
        sstv_encoder_init(&encoder, readPixel, &image, 0U, 1U, 48000U));
    REQUIRE_FALSE(
        sstv_encoder_init(&encoder, readPixel, &image, 1U, 1U, 7000U));
    REQUIRE_FALSE(
        sstv_encoder_init(&encoder, readPixel, &image, 321U, 1U, 48000U));
    REQUIRE_FALSE(sstv_encoder_init(&encoder, nullptr, &image, 1U, 1U, 48000U));
}

TEST_CASE("Martin M1 header ends at the first line sync", "[sstv]")
{
    constexpr size_t HEADER_SAMPLES = 43680U;
    const uint32_t pixels[] = { 0xFF0000U, 0x00FF00U };
    struct testImage image = { pixels, 2U };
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
    sstv_encoder_terminate(&encoder);
}

TEST_CASE("Martin M1 transmission has the nominal length", "[sstv]")
{
    // 910 ms header, then 256 lines of 446.446 ms: sync, four porches and
    // three colour scans. A wrong line length slants the received image.
    constexpr uint64_t HEADER_US = 910000U;
    constexpr uint64_t LINE_US = 4862U + 4U * 572U + 3U * 146432U;
    constexpr uint64_t TOTAL_US = HEADER_US + 256U * LINE_US;
    const uint32_t pixel[] = { 0U };
    struct testImage image = { pixel, 1U };
    std::array<int16_t, 4096U> samples;
    struct sstv_encoder encoder;

    for (const uint32_t rate : { 8000U, 44100U, 48000U }) {
        REQUIRE(sstv_encoder_init(&encoder, readPixel, &image, 1U, 1U, rate));
        uint64_t total = 0U;
        while (sstv_encoder_active(&encoder))
            total += sstv_encoder_generate(&encoder, samples.data(),
                                           samples.size());
        REQUIRE(total == (TOTAL_US * rate + 500000U) / 1000000U);
        sstv_encoder_terminate(&encoder);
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

    struct testImage compactImage = { bars, 8U };
    struct testImage fullImage = { pixels.data(), 160U };
    struct sstv_encoder compact;
    struct sstv_encoder full;
    REQUIRE(
        sstv_encoder_init(&compact, readPixel, &compactImage, 8U, 1U, 8000U));
    REQUIRE(sstv_encoder_init(&full, readPixel, &fullImage, 160U, 128U, 8000U));
    std::array<int16_t, 512U> compactSamples;
    std::array<int16_t, 512U> fullSamples;
    while (sstv_encoder_active(&compact)) {
        const size_t count = sstv_encoder_generate(
            &compact, compactSamples.data(), compactSamples.size());
        REQUIRE(
            sstv_encoder_generate(&full, fullSamples.data(), fullSamples.size())
            == count);
        REQUIRE(std::equal(compactSamples.begin(),
                           compactSamples.begin() + count,
                           fullSamples.begin()));
    }
    REQUIRE_FALSE(sstv_encoder_active(&full));
    sstv_encoder_terminate(&compact);
    sstv_encoder_terminate(&full);
}

TEST_CASE("Robot transmissions have the nominal length", "[sstv]")
{
    // 910 ms header, then 240 lines of 150 ms (Robot 36) or 300 ms (72)
    struct lengthCase {
        enum sstv_mode mode;
        uint64_t lineUs;
    };
    static constexpr lengthCase CASES[] = {
        { SSTV_MODE_ROBOT_36, 9000U + 3000U + 88000U + 4500U + 1500U + 44000U },
        { SSTV_MODE_ROBOT_72,
          9000U + 3000U + 138000U + 2U * 6000U + 2U * 69000U },
    };
    const uint32_t pixel[] = { 0U };
    struct testImage image = { pixel, 1U };
    std::array<int16_t, 4096U> samples;
    struct sstv_encoder encoder;

    for (const lengthCase &mode : CASES) {
        const uint64_t totalUs = 910000U + 240U * mode.lineUs;
        for (const uint32_t rate : { 8000U, 44100U, 48000U }) {
            REQUIRE(sstv_encoder_init_mode(&encoder, mode.mode, readPixel,
                                           &image, 1U, 1U, rate));
            uint64_t total = 0U;
            while (sstv_encoder_active(&encoder))
                total += sstv_encoder_generate(&encoder, samples.data(),
                                               samples.size());
            REQUIRE(total == (totalUs * rate + 500000U) / 1000000U);
            sstv_encoder_terminate(&encoder);
        }
    }
}

// Rising zero crossings of the 30 ms VIS slot that starts at the given time
static size_t visSlotCrossings(const std::array<int16_t, 48000U> &samples,
                               const size_t slot)
{
    // 610 ms of leaders and break, then 30 ms slots, at 48 kHz
    const size_t start = (610U + 30U * slot) * 48U;
    size_t crossings = 0U;
    for (size_t i = start + 1U; i < start + 30U * 48U; i++)
        if ((samples[i - 1U] <= 0) && (samples[i] > 0))
            crossings++;

    return crossings;
}

TEST_CASE("SSTV encoder sends each mode's VIS code", "[sstv]")
{
    struct visCase {
        enum sstv_mode mode;
        uint8_t vis;
    };
    static constexpr visCase CASES[] = {
        { SSTV_MODE_MARTIN_M1, 44U },
        { SSTV_MODE_ROBOT_36, 8U },
        { SSTV_MODE_ROBOT_72, 12U },
    };
    const uint32_t pixel[] = { 0U };
    struct testImage image = { pixel, 1U };
    static std::array<int16_t, 48000U> samples;
    struct sstv_encoder encoder;

    for (const visCase &mode : CASES) {
        REQUIRE(sstv_encoder_init_mode(&encoder, mode.mode, readPixel, &image,
                                       1U, 1U, 48000U));
        REQUIRE(sstv_encoder_generate(&encoder, samples.data(), samples.size())
                == samples.size());

        // Start bit 1200 Hz, seven bits and even parity: 1100 Hz is a one
        REQUIRE(visSlotCrossings(samples, 0U) == 36U);
        uint8_t code = 0U;
        uint8_t ones = 0U;
        for (size_t bit = 0U; bit < 8U; bit++) {
            const size_t crossings = visSlotCrossings(samples, bit + 1U);
            REQUIRE(((crossings == 33U) || (crossings == 39U)));
            if (crossings == 33U) {
                ones++;
                if (bit < 7U)
                    code |= 1U << bit;
            }
        }
        REQUIRE(code == mode.vis);
        REQUIRE((ones % 2U) == 0U);
        sstv_encoder_terminate(&encoder);
    }
}

static void requireTone(const int16_t *samples, const size_t startUs,
                        const size_t durationUs, const size_t frequency,
                        const size_t rate = 48000U)
{
    const size_t start = startUs * rate / 1000000U;
    const size_t end = (startUs + durationUs) * rate / 1000000U;
    size_t crossings = 0U;
    for (size_t i = start + 1U; i < end; i++)
        if ((samples[i - 1U] <= 0) && (samples[i] > 0))
            crossings++;

    const size_t expected = frequency * durationUs / 1000000U;
    REQUIRE(crossings + 1U >= expected);
    REQUIRE(crossings <= expected + 1U);
}

TEST_CASE("Robot line tones and color channels match the specification",
          "[sstv]")
{
    constexpr size_t HEADER_US = 910000U;
    static std::array<int16_t, 65000U> samples;
    std::array<uint32_t, 240U> pixels;
    pixels.fill(0xFF0000U);
    pixels[1] = 0x0000FFU;
    struct testImage image = { pixels.data(), 1U };
    struct sstv_encoder encoder;

    REQUIRE(sstv_encoder_init_mode(&encoder, SSTV_MODE_ROBOT_36, readPixel,
                                   &image, 1U, 240U, 48000U));
    REQUIRE(sstv_encoder_generate(&encoder, samples.data(), samples.size())
            == samples.size());
    // Red line: Y=81. Blue line: Y=41.
    requireTone(samples.data(), HEADER_US + 12000U, 88000U, 1754U);
    requireTone(samples.data(), HEADER_US + 100000U, 4500U, 1500U);
    requireTone(samples.data(), HEADER_US + 106000U, 44000U, 2049U);
    requireTone(samples.data(), HEADER_US + 150000U + 12000U, 88000U, 1628U);
    requireTone(samples.data(), HEADER_US + 150000U + 100000U, 4500U, 2300U);
    requireTone(samples.data(), HEADER_US + 150000U + 106000U, 44000U, 2017U);
    sstv_encoder_terminate(&encoder);

    REQUIRE(sstv_encoder_init_mode(&encoder, SSTV_MODE_ROBOT_72, readPixel,
                                   &image, 1U, 240U, 48000U));
    REQUIRE(sstv_encoder_generate(&encoder, samples.data(), samples.size())
            == samples.size());
    // Red line: Y=81, R-Y=240, B-Y=90.
    requireTone(samples.data(), HEADER_US + 12000U, 138000U, 1754U);
    requireTone(samples.data(), HEADER_US + 150000U, 4500U, 1500U);
    requireTone(samples.data(), HEADER_US + 156000U, 69000U, 2252U);
    requireTone(samples.data(), HEADER_US + 225000U, 4500U, 2300U);
    requireTone(samples.data(), HEADER_US + 231000U, 69000U, 1782U);
    sstv_encoder_terminate(&encoder);
}

TEST_CASE("Robot 36 averages chroma across contrasting adjacent rows", "[sstv]")
{
    constexpr size_t HEADER_US = 910000U;
    static std::array<int16_t, 120000U> samples;
    std::array<uint32_t, 480U> pixels = {};
    pixels[0] = 0xFF0000U;
    pixels[1] = 0x0000FFU;
    pixels[2] = 0x0000FFU;
    pixels[3] = 0x00FF00U;
    struct testImage image = { pixels.data(), 2U };
    struct sstv_encoder encoder;

    for (const size_t rate : { 8000U, 44100U, 48000U, 96000U }) {
        CAPTURE(rate);
        REQUIRE(sstv_encoder_init_mode(&encoder, SSTV_MODE_ROBOT_36, readPixel,
                                       &image, 2U, 240U, rate));
        const size_t count = (HEADER_US + 300000U) * rate / 1000000U;
        REQUIRE(sstv_encoder_generate(&encoder, samples.data(), count)
                == count);

        // Left: red/blue, right: blue/green. Both chroma use the pair.
        requireTone(samples.data(), HEADER_US + 108000U, 18000U, 2049U, rate);
        requireTone(samples.data(), HEADER_US + 130000U, 18000U, 1725U, rate);
        requireTone(samples.data(), HEADER_US + 258000U, 18000U, 2017U, rate);
        requireTone(samples.data(), HEADER_US + 280000U, 18000U, 1961U, rate);

        sstv_encoder_terminate(&encoder);
        REQUIRE_FALSE(sstv_encoder_active(&encoder));
        REQUIRE(sstv_encoder_generate(&encoder, samples.data(), count) == 0U);
    }
}

// Records the rows read, to check that they never go back
struct rowOrder {
    uint16_t last;
    uint16_t transitions;
    bool backwards;
};

static uint32_t recordRow(void *ctx, uint16_t x, uint16_t y)
{
    struct rowOrder *order = static_cast<struct rowOrder *>(ctx);
    (void)x;
    if (y < order->last)
        order->backwards = true;
    if (y != order->last)
        order->transitions++;
    order->last = y;
    return 0x808080U;
}

TEST_CASE("SSTV encoder reads rows in increasing order", "[sstv]")
{
    std::array<int16_t, 4096U> samples;
    struct sstv_encoder encoder;

    for (size_t mode = 0U; mode < SSTV_MODES; mode++) {
        struct rowOrder order = { 0U, 0U, false };
        REQUIRE(sstv_encoder_init_mode(&encoder,
                                       static_cast<enum sstv_mode>(mode),
                                       recordRow, &order, 160U, 128U, 8000U));
        while (sstv_encoder_active(&encoder))
            sstv_encoder_generate(&encoder, samples.data(), samples.size());
        REQUIRE_FALSE(order.backwards);
        REQUIRE(order.last == 127U);
        REQUIRE(order.transitions == 127U);
        sstv_encoder_terminate(&encoder);
    }

    REQUIRE_FALSE(sstv_encoder_init_mode(&encoder, SSTV_MODES, recordRow,
                                         nullptr, 1U, 1U, 8000U));
    REQUIRE_FALSE(sstv_encoder_init_mode(&encoder,
                                         static_cast<enum sstv_mode>(-1),
                                         recordRow, nullptr, 1U, 1U, 8000U));
}

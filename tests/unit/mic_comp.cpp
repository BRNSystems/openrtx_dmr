/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "core/mic_comp.h"

static constexpr size_t BLOCK = 160;
static constexpr size_t SECOND = 8000;

/**
 * A 400 Hz tone.
 */
static std::vector<int16_t> tone(const double peak, const size_t count)
{
    std::vector<int16_t> samples(count);
    for (size_t i = 0; i < count; i++)
        samples[i] = std::lround(peak * std::sin(2 * M_PI * i / 20));
    return samples;
}

static int peakOf(const std::vector<int16_t> &samples, const size_t from)
{
    int peak = 0;
    for (size_t i = from; i < samples.size(); i++)
        peak = std::max(peak, std::abs((int)samples[i]));
    return peak;
}

static void run(struct micComp *c, const uint8_t mode,
                std::vector<int16_t> &samples)
{
    for (size_t i = 0; i < samples.size(); i += BLOCK)
        micComp_apply(c, mode, &samples[i],
                      std::min(BLOCK, samples.size() - i));
}

/**
 * Peak a steady tone ends with.
 */
static int after(const uint8_t mode, const double peak)
{
    struct micComp c;
    micComp_reset(&c);
    std::vector<int16_t> samples = tone(peak, SECOND);
    run(&c, mode, samples);
    return peakOf(samples, SECOND / 2);
}

TEST_CASE("Compressor off leaves the samples alone", "[audio][comp]")
{
    struct micComp c;
    micComp_reset(&c);
    std::vector<int16_t> samples = tone(900, SECOND);
    const std::vector<int16_t> before = samples;

    run(&c, MIC_COMP_OFF, samples);
    REQUIRE(samples == before);
    run(&c, MIC_COMP_NUM, samples);
    REQUIRE(samples == before);
}

TEST_CASE("Compressor halves the range of speech", "[audio][comp]")
{
    // 12 dB apart, 6 dB afterwards; the level kept is 12000
    REQUIRE(std::abs(after(MIC_COMP_STRONG, 12000) - 12000) < 250);
    REQUIRE(std::abs(after(MIC_COMP_STRONG, 3000) - 6000) < 150);
    REQUIRE(std::abs(after(MIC_COMP_STRONG, 24000) - 16970) < 350);
}

TEST_CASE("Compressor raises as much as its setting", "[audio][comp]")
{
    REQUIRE(std::abs(after(MIC_COMP_LIGHT, 700) - 1400) < 20);
    REQUIRE(std::abs(after(MIC_COMP_MEDIUM, 700) - 2800) < 40);
    REQUIRE(std::abs(after(MIC_COMP_STRONG, 170) - 170 * 1.4) < 15);
}

TEST_CASE("Compressor adds no noise in a pause", "[audio][comp]")
{
    struct micComp c;
    micComp_reset(&c);
    std::vector<int16_t> speech = tone(2000, SECOND);
    std::vector<int16_t> pause = tone(80, SECOND);

    run(&c, MIC_COMP_STRONG, speech);
    const std::vector<int16_t> before = pause;
    run(&c, MIC_COMP_STRONG, pause);

    // Back at the gain 1 after 400 ms, and the same samples from then on
    const size_t settled = SECOND * 2 / 5;
    REQUIRE(std::equal(pause.begin() + settled, pause.end(),
                       before.begin() + settled));
}

TEST_CASE("Compressor never wraps", "[audio][comp]")
{
    struct micComp c;
    micComp_reset(&c);
    std::vector<int16_t> samples = tone(600, SECOND);
    run(&c, MIC_COMP_STRONG, samples);

    // The gain is at its highest as the loudest samples come
    std::vector<int16_t> loud(BLOCK, INT16_MIN);
    run(&c, MIC_COMP_STRONG, loud);
    for (const int16_t sample : loud)
        REQUIRE(sample < 0);
}

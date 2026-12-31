/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "core/low_shelf.hpp"

static constexpr float EXCESS = 1.7f;
static constexpr uint32_t CORNER = 100;
static constexpr uint32_t RATE = 48000;

/**
 * Gain of a filter for a sine tone, once it has settled.
 *
 * @param freq: frequency of the tone, in Hz.
 * @return peak of the output, for an input peak of 1.
 */
static float toneGain(const float freq)
{
    LowShelf shelf(EXCESS, CORNER, RATE);
    float peak = 0.0f;

    for (size_t i = 0; i < 2 * RATE; i++) {
        const float phase = std::fmod(freq * i / RATE, 1.0f);
        const float out = shelf(std::sin(6.2831853f * phase));
        if (i >= RATE)
            peak = std::max(peak, std::fabs(out));
    }

    return peak;
}

TEST_CASE("Low shelf takes back the excess of low frequencies", "[dsp]")
{
    REQUIRE(std::fabs(toneGain(5.0f) - (1.0f / EXCESS)) < 0.01f);
    REQUIRE(std::fabs(toneGain(2400.0f) - 1.0f) < 0.01f);
}

TEST_CASE("Low shelf starts afresh after a reset", "[dsp]")
{
    LowShelf shelf(EXCESS, CORNER, RATE);
    const float first = shelf(1.0f);
    for (size_t i = 0; i < RATE; i++)
        shelf(1.0f);

    REQUIRE(std::fabs(shelf(1.0f) - (1.0f / EXCESS)) < 0.01f);
    shelf.reset();
    REQUIRE(shelf(1.0f) == first);
}

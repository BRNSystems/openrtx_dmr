/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "core/voice_level.h"

static constexpr size_t FRAME = 160;
using Frame = std::array<int16_t, FRAME>;

/**
 * A 20 ms frame of a 400 Hz tone.
 */
static Frame tone(const double peak)
{
    Frame frame;
    for (size_t i = 0; i < FRAME; i++)
        frame[i] = std::lround(peak * std::sin(2 * M_PI * i / 20));
    return frame;
}

static int peakOf(const Frame &frame)
{
    int peak = 0;
    for (const int16_t sample : frame)
        peak = std::max(peak, std::abs((int)sample));
    return peak;
}

/**
 * Peak of the last of a number of equal frames.
 */
static int after(struct voiceLevel *v, const uint8_t mode, const double peak,
                 const int frames)
{
    Frame frame = {};
    for (int i = 0; i < frames; i++) {
        frame = tone(peak);
        voiceLevel_apply(v, mode, frame.data(), FRAME);
    }
    return peakOf(frame);
}

TEST_CASE("Voices as sent are left alone", "[audio][level]")
{
    struct voiceLevel v;
    voiceLevel_reset(&v);
    Frame frame = tone(20000);
    const Frame before = frame;

    voiceLevel_apply(&v, VOICE_LEVEL_AS_SENT, frame.data(), FRAME);
    REQUIRE(frame == before);
    voiceLevel_apply(&v, VOICE_LEVEL_NUM, frame.data(), FRAME);
    REQUIRE(frame == before);
}

TEST_CASE("Fixed voice gains", "[audio][level]")
{
    struct voiceLevel v;
    voiceLevel_reset(&v);
    REQUIRE(after(&v, VOICE_LEVEL_M6DB, 1000, 2) == 500);
    REQUIRE(after(&v, VOICE_LEVEL_P6DB, 1000, 2) == 2000);
    REQUIRE(after(&v, VOICE_LEVEL_P12DB, 1000, 2) == 4000);
    // Never wraps round
    REQUIRE(after(&v, VOICE_LEVEL_P12DB, 32000, 2) == 32768);
}

TEST_CASE("Automatic voice gain makes talkers alike", "[audio][level]")
{
    struct voiceLevel v;
    voiceLevel_reset(&v);

    const int soft = after(&v, VOICE_LEVEL_AUTO, 2000, 200);
    REQUIRE(soft > 11500);
    REQUIRE(soft <= 12000);

    // A loud talker next: turned down after one frame
    after(&v, VOICE_LEVEL_AUTO, 24000, 1);
    REQUIRE(after(&v, VOICE_LEVEL_AUTO, 24000, 1) <= 12000);

    // Rising takes time, a pause changes nothing, and noise stays noise
    REQUIRE(after(&v, VOICE_LEVEL_AUTO, 2000, 5) < 2000);
    const uint16_t gain = v.gain;
    after(&v, VOICE_LEVEL_AUTO, 100, 500);
    REQUIRE(v.gain == gain);
    REQUIRE(after(&v, VOICE_LEVEL_AUTO, 500, 2000) == 4000);
}

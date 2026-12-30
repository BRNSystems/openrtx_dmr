/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/MskDemodulator.hpp"

#include <cmath>

static constexpr float TURN = 6.2831853f;

MskDemodulator::MskDemodulator()
    : history{}, line{}, time(0), linePos(0), shiftPos(0)
{
    // Half a cosine over two bits, the pulse of MSK, moved to the centre
    const float bit = static_cast<float>(SAMPLES_3_BITS) / 3.0f;
    float sum = 0.0f;
    for (size_t i = 0; i < TAPS; i++) {
        const float t = static_cast<float>(i) - (TAPS / 2);
        const float pulse = cosf(TURN * t / (4.0f * bit));
        const float angle = TURN * CENTRE * t / SAMPLE_RATE;
        tapRe[i] = pulse * cosf(angle);
        tapIm[i] = -pulse * sinf(angle); // The oldest sample comes first
        sum += pulse;
    }

    for (size_t i = 0; i < TAPS; i++) {
        tapRe[i] /= sum;
        tapIm[i] /= sum;
    }

    for (size_t i = 0; i < SAMPLES_3_BITS; i++) {
        const float angle = TURN * LOW_TONE * i / SAMPLE_RATE;
        shiftRe[i] = cosf(angle);
        shiftIm[i] = -sinf(angle);
    }
}

MskDemodulator::~MskDemodulator()
{
}

void MskDemodulator::update(const int16_t sample)
{
    line[linePos] = sample;
    linePos = (linePos + 1) % TAPS;

    // linePos is the oldest one now
    float re = 0.0f;
    float im = 0.0f;
    size_t pos = linePos;
    for (size_t i = 0; i < TAPS; i++) {
        re += tapRe[i] * line[pos];
        im += tapIm[i] * line[pos];
        pos++;
        if (pos == TAPS)
            pos = 0;
    }

    const float c = shiftRe[shiftPos];
    const float s = shiftIm[shiftPos];
    shiftPos = (shiftPos + 1) % SAMPLES_3_BITS;

    time++;
    struct point &out = history[time % HISTORY];
    out.re = static_cast<int16_t>((re * c) - (im * s));
    out.im = static_cast<int16_t>((re * s) + (im * c));
}

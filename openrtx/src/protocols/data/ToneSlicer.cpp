/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ToneSlicer.hpp"

#include <cmath>

/// The filters forget a little, so that rounding errors die out.
static constexpr float DECAY = 0.9995f;

ToneSlicer::ToneSlicer(const float mark, const float space,
                       const float bitSamples, const uint8_t window)
    : line{}
    , step(1.0f / bitSamples)
    , phase(0.0f)
    , window(window)
    , linePos(0)
    , level(false)
{
    initTone(markTone, mark);
    initTone(spaceTone, space);
}

ToneSlicer::~ToneSlicer()
{
}

void ToneSlicer::initTone(struct Tone &tone, const float frequency) const
{
    const float turn = 2.0f * 3.14159265f * frequency / SAMPLE_RATE;
    const float faded = powf(DECAY, window);

    tone.stepRe = DECAY * cosf(turn);
    tone.stepIm = DECAY * sinf(turn);
    tone.endRe = faded * cosf(turn * window);
    tone.endIm = faded * sinf(turn * window);
    tone.re = 0.0f;
    tone.im = 0.0f;
}

float ToneSlicer::filter(struct Tone &tone, const float in, const float out)
{
    const float re = (tone.re * tone.stepRe) - (tone.im * tone.stepIm);
    const float im = (tone.re * tone.stepIm) + (tone.im * tone.stepRe);

    tone.re = re + in - (out * tone.endRe);
    tone.im = im - (out * tone.endIm);
    return (tone.re * tone.re) + (tone.im * tone.im);
}

bool ToneSlicer::update(const float in)
{
    const float out = line[linePos];
    line[linePos] = in;
    linePos = (linePos + 1) % window;

    const bool now = filter(markTone, in, out) > filter(spaceTone, in, out);
    if (now != level) {
        // The filters change half a bit after the bit: phase 0 is there
        phase -= LOOP_GAIN * ((phase > 0.5f) ? (phase - 1.0f) : phase);
        level = now;
    }

    const float before = phase;
    phase += step;
    if ((before < 0.5f) && (phase >= 0.5f))
        return true;
    if (phase >= 1.0f)
        phase -= 1.0f;

    return false;
}

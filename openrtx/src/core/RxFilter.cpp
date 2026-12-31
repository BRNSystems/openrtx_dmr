/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/RxFilter.hpp"

#include <cmath>
#include <new>

/*
 * Coefficients: Robert Bristow-Johnson, "Audio EQ Cookbook", W3C Working
 * Group Note, https://www.w3.org/TR/audio-eq-cookbook/
 */

static constexpr float TWO_PI = 6.2831853f;
static constexpr float RATE_HZ = 8000.0f;
static constexpr float BASS_HZ = 400.0f;
static constexpr float MID_HZ = 1000.0f;
static constexpr float MID_Q = 0.7f;
static constexpr float TREBLE_HZ = 2200.0f;
static constexpr float NOTCH_WIDTH_HZ = 100.0f;
static constexpr float LOW_CUT_HZ = 300.0f;         ///< Above the CTCSS tones.
static constexpr float FLAT_Q = 0.7071f;            ///< Butterworth.
static constexpr float DE_EMPHASIS_GAIN = 0.663f;   ///< 1 at 1000 Hz.
static constexpr float FULL_SCALE = 32767.0f;
static constexpr float GAIN_RETURN = 1.0f / 800.0f; ///< In a tenth of a second.
static constexpr uint8_t NOTCH_HOLD_S = 2;

/// A of the cookbook, 10^(dB / 40), for steps of 3 dB up.
static constexpr float AMPLITUDES[RX_EQ_STEPS + 1] = {
    1.0f, 1.188502f, 1.412538f, 1.678804f, 1.995262f,
};
static_assert(RX_EQ_STEP_DB == 3, "AMPLITUDES is for steps of 3 dB");

static float amplitude(const int8_t step)
{
    return (step < 0) ? (1.0f / AMPLITUDES[-step]) : AMPLITUDES[step];
}

RxFilter::RxFilter() : config(), notchHz(0.0f), gain(1.0f), without(0)
{
}

RxFilter::~RxFilter()
{
}

void RxFilter::Section::set(const std::array<float, 3> &b,
                            const std::array<float, 3> &a)
{
    for (size_t i = 0; i < num.size(); i++) {
        num[i] = b[i] / a[0];
        den[i] = a[i] / a[0];
    }
}

void RxFilter::setShelf(Section &section, const int8_t step, const float freq,
                        const float side)
{
    const float a = amplitude(step);
    const float w = TWO_PI * freq / RATE_HZ;
    // The high shelf is the low one with the sign of the cosine changed
    const float c = side * cosf(w);
    const float up = a + 1.0f;
    const float down = a - 1.0f;
    // Shelf slope 1: alpha is sin(w) / sqrt(2)
    const float slope = sinf(w) * sqrtf(2.0f * a);

    section.set({ a * (up - (down * c) + slope),
                  side * 2.0f * a * (down - (up * c)),
                  a * (up - (down * c) - slope) },
                { up + (down * c) + slope, side * -2.0f * (down + (up * c)),
                  up + (down * c) - slope });
    section.on = (step != 0);
}

void RxFilter::setPeak(Section &section, const int8_t step)
{
    const float a = amplitude(step);
    const float w = TWO_PI * MID_HZ / RATE_HZ;
    const float alpha = sinf(w) / (2.0f * MID_Q);
    const float middle = -2.0f * cosf(w);

    section.set({ 1.0f + (alpha * a), middle, 1.0f - (alpha * a) },
                { 1.0f + (alpha / a), middle, 1.0f - (alpha / a) });
    section.on = (step != 0);
}

void RxFilter::takeDiscriminator()
{
    const float w = TWO_PI * LOW_CUT_HZ / RATE_HZ;
    const float alpha = sinf(w) / (2.0f * FLAT_Q);
    const float c = cosf(w);

    sections[LOW_CUT].set({ (1.0f + c) / 2.0f, -(1.0f + c), (1.0f + c) / 2.0f },
                          { 1.0f + alpha, -2.0f * c, 1.0f - alpha });
    sections[LOW_CUT].on = true;

    // Two poles and a zero at 0 Hz: above the poles 6 dB an octave down
    const float pole = expf(-w);
    sections[DE_EMPHASIS].set({ DE_EMPHASIS_GAIN, -DE_EMPHASIS_GAIN, 0.0f },
                              { 1.0f, -2.0f * pole, pole * pole });
    sections[DE_EMPHASIS].on = true;
}

void RxFilter::setNotch(const float freq)
{
    notchHz = freq;
    sections[NOTCH].on = (freq > 0.0f);
    if (freq <= 0.0f)
        return;

    const float w = TWO_PI * freq / RATE_HZ;
    // Not from Q: this keeps the width the same at every frequency
    const float alpha = tanf(TWO_PI * NOTCH_WIDTH_HZ / (2.0f * RATE_HZ));
    const float middle = -2.0f * cosf(w);

    sections[NOTCH].set({ 1.0f, middle, 1.0f },
                        { 1.0f + alpha, middle, 1.0f - alpha });
}

void RxFilter::configure(const struct rxFilterConfig &cfg)
{
    if (cfg.bass != config.bass)
        setShelf(sections[BASS], cfg.bass, BASS_HZ, 1.0f);
    if (cfg.mid != config.mid)
        setPeak(sections[MID], cfg.mid);
    if (cfg.treble != config.treble)
        setShelf(sections[TREBLE], cfg.treble, TREBLE_HZ, -1.0f);

    if ((cfg.notch != config.notch) || (cfg.notchHz != config.notchHz)) {
        setNotch((cfg.notch == RX_NOTCH_MANUAL) ? cfg.notchHz : 0.0f);
        // Without memory for it there is no notch
        finder.reset((cfg.notch == RX_NOTCH_AUTO) ? new (std::nothrow)
                                                        ToneFinder() :
                                                    nullptr);
        without = 0;
    }

    config = cfg;
}

void RxFilter::followTone()
{
    const float freq = finder->frequency();

    if (freq > 0.0f) {
        setNotch(freq);
        without = 0;
        return;
    }

    if (without < NOTCH_HOLD_S)
        without++;
    if ((without == NOTCH_HOLD_S) && (notchHz > 0.0f))
        setNotch(0.0f);
}

void RxFilter::process(int16_t *samples, const size_t count)
{
    if ((finder != nullptr) && finder->update(samples, count))
        followTone();

    for (size_t i = 0; i < count; i++) {
        float value = samples[i];

        for (Section &section : sections) {
            if (section.on)
                value = section.filter(value);
        }

        const float size = fabsf(value);
        gain += (1.0f - gain) * GAIN_RETURN;
        if ((size * gain) > FULL_SCALE)
            gain = FULL_SCALE / size;

        samples[i] = static_cast<int16_t>(value * gain);
    }
}

float RxFilter::notchFrequency() const
{
    return notchHz;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ToneFinder.hpp"

#include <algorithm>
#include <cmath>

static constexpr float TWO_PI = 6.2831853f;

/// Smallest power of the tone over the mean power of the other frequencies.
static constexpr float STEADY_RATIO = 4.0f;

/// Power of a tone of 30 of 32767: below it nobody hears one.
static constexpr float POWER_MIN = 5.8e6f;

ToneFinder::ToneFinder() : bins(coeffs), found(0.0f), samplesIn(0)
{
    for (size_t i = 0; i < BINS; i++)
        coeffs[i] = 2.0f * cosf(TWO_PI * (FIRST_BIN + i) / BLOCK_SAMPLES);

    reset();
}

ToneFinder::~ToneFinder()
{
}

void ToneFinder::reset()
{
    sum.fill(0.0f);
    least.fill(INFINITY);
    blocksIn = 0;
}

bool ToneFinder::update(const int16_t *samples, const size_t count)
{
    bool ready = false;

    for (size_t i = 0; i < count; i++) {
        bins.sample(samples[i]);
        samplesIn++;
        if (samplesIn < BLOCK_SAMPLES)
            continue;

        samplesIn = 0;
        takeBlock();
        if (blocksIn == BLOCKS) {
            decide();
            ready = true;
        }
    }

    return ready;
}

float ToneFinder::frequency() const
{
    return found;
}

void ToneFinder::takeBlock()
{
    for (size_t i = 0; i < BINS; i++) {
        const float power = bins.power(i);
        sum[i] += power;
        least[i] = std::min(least[i], power);
    }

    bins.reset();
    blocksIn++;
}

void ToneFinder::decide()
{
    size_t best = 0;
    float total = 0.0f;

    for (size_t i = 0; i < BINS; i++) {
        total += sum[i];
        if (least[i] > least[best])
            best = i;
    }

    // A tone between two frequencies is in both
    const float below = (best > 0) ? sum[best - 1] : 0.0f;
    const float above = (best < (BINS - 1)) ? sum[best + 1] : 0.0f;
    const float others = std::max(total - sum[best] - below - above, 0.0f)
                       / ((BINS - 3) * BLOCKS);
    const float power = least[best];

    found = 0.0f;
    if ((power > POWER_MIN) && (power > (STEADY_RATIO * others))) {
        // Between k and k + 1 their amplitudes are as 1 - x to x
        const float floor = others * BLOCKS;
        const float side =
            sqrtf(std::max(std::max(below, above) - floor, 0.0f));
        const float part = side / (side + sqrtf(sum[best]));

        found = BIN_HZ * (FIRST_BIN + best + ((above > below) ? part : -part));
    }

    reset();
}

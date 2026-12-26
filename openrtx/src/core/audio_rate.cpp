/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <array>
#include <cstring>
#include <new>
#include "core/audio_rate.h"
#include "core/dsp.h"
#include "core/fir.hpp"
#include "core/settings.h"

static constexpr size_t TAPS = 7;       ///< Taps of the widest window.
static constexpr uint8_t RATIO_MAX = 4; ///< Widest window: 4 averaged twice.

/*
 * Two averages of `ratio` samples one after the other: a triangle of
 * 2 * ratio - 1 taps, normalised, padded with zeros.
 */
using window = std::array<float, TAPS>;
static constexpr std::array<window, RATIO_MAX + 1> windows = { {
    { { 1, 0, 0, 0, 0, 0, 0 } },
    { { 1, 0, 0, 0, 0, 0, 0 } },
    { { 0.25f, 0.5f, 0.25f, 0, 0, 0, 0 } },
    { { 1 / 9.0f, 2 / 9.0f, 3 / 9.0f, 2 / 9.0f, 1 / 9.0f, 0, 0 } },
    { { 1 / 16.0f, 2 / 16.0f, 3 / 16.0f, 4 / 16.0f, 3 / 16.0f, 2 / 16.0f,
        1 / 16.0f } },
} };

struct audioDecimator {
    audioDecimator(const uint8_t r, const bool tri)
        : ratio(r)
        , triangle(tri)
        , count(0)
        , fir(windows[(r <= RATIO_MAX) ? r : 0])
    {
        dsp_resetState(boxcar);
    }

    uint8_t ratio;                ///< Input samples per output one.
    bool triangle;                ///< Triangular window, else the average.
    uint8_t count;                ///< Input samples since the last output.
    struct decimatorState boxcar; ///< State of the average.
    Fir<TAPS> fir;                ///< The triangular window.
};

uint32_t audioRate_hzOf(const uint8_t setting)
{
    const bool wide = (setting == AUDIO_RATE_16K)
                   && (CONFIG_SPEAKER_RATE_MAX >= AUDIO_RATE_HZ_16K);

    return wide ? AUDIO_RATE_HZ_16K : AUDIO_RATE_HZ_8K;
}

bool audioRate_supported(const uint32_t hz)
{
    return (hz == AUDIO_RATE_HZ_8K) || (hz == AUDIO_RATE_HZ_16K);
}

size_t audioRate_block(const uint32_t hz)
{
    return (hz * AUDIO_BLOCK_MS) / 1000;
}

uint32_t audioRate_inputHz(const uint32_t hz, const uint8_t oversample)
{
    uint32_t ratio = oversample;

    if (hz == AUDIO_RATE_HZ_16K) {
        ratio = oversample / 2;
        if (ratio == 0)
            ratio = 1;
    } else if (ratio == 0) {
        ratio = 1;
    }

    return hz * ratio;
}

struct audioDecimator *audioDecimator_createRatio(const uint8_t ratio,
                                                  const bool triangle)
{
    // Past the widest window the average is all there is
    const bool tri = triangle && (ratio <= RATIO_MAX);

    return new (std::nothrow) audioDecimator(ratio ? ratio : 1, tri);
}

struct audioDecimator *audioDecimator_create(const uint32_t hz,
                                             const uint8_t oversample)
{
    const uint8_t ratio =
        static_cast<uint8_t>(audioRate_inputHz(hz, oversample) / hz);

    return audioDecimator_createRatio(ratio, hz == AUDIO_RATE_HZ_16K);
}

void audioDecimator_destroy(struct audioDecimator *d)
{
    delete d;
}

bool audioDecimator_step(struct audioDecimator *d, int16_t *sample)
{
    if (!d->triangle)
        return dsp_decimator(&d->boxcar, sample, d->ratio);

    const float y = d->fir(static_cast<float>(*sample));
    if (++d->count < d->ratio)
        return false;

    d->count = 0;
    if (y > INT16_MAX)
        *sample = INT16_MAX;
    else if (y < INT16_MIN)
        *sample = INT16_MIN;
    else
        *sample = static_cast<int16_t>(y);

    return true;
}

int16_t audioRate_interpolate(const int16_t prev, const int16_t *in,
                              const size_t count, const uint8_t steps,
                              int16_t *out)
{
    int32_t last = prev;

    for (size_t i = 0; i < count; i++) {
        const int32_t step = in[i] - last;
        for (int32_t k = 1; k <= steps; k++)
            *out++ = static_cast<int16_t>(last + ((step * k) / steps));
        last = in[i];
    }

    return static_cast<int16_t>(last);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <array>
#include <cmath>

#include "core/fir.hpp"
#include "FmCopy.hpp"

static constexpr size_t TAPS = 63;
static constexpr float CUTOFF = 2750.0f / 24000.0f; ///< Of the sample rate.
static constexpr size_t DECIMATION = 3;             ///< 24 kHz to 8 kHz.

std::vector<int16_t> FmCopy::baseband8k(const std::vector<int16_t> &baseband)
{
    static std::array<float, TAPS> taps;

    // Windowed sinc, Hamming window, unity gain at DC
    float sum = 0.0f;
    for (size_t i = 0; i < TAPS; i++) {
        float n = static_cast<float>(i) - ((TAPS - 1) / 2.0f);
        float sinc = 2.0f * CUTOFF;
        if (n != 0.0f)
            sinc = std::sin(2.0f * M_PI * CUTOFF * n) / (M_PI * n);

        float window = 0.54f - (0.46f * std::cos(2.0f * M_PI * i / (TAPS - 1)));
        taps[i] = sinc * window;
        sum += taps[i];
    }

    for (auto &tap : taps)
        tap /= sum;

    Fir<TAPS> lowpass(taps);
    std::vector<int16_t> out;
    for (size_t i = 0; i < baseband.size(); i++) {
        float filtered = lowpass(static_cast<float>(baseband[i]));
        if ((i % DECIMATION) == 0)
            out.push_back(static_cast<int16_t>(filtered));
    }

    return out;
}

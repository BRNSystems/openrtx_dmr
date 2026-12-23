/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTERPOLATOR_H
#define INTERPOLATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include "core/fir.hpp"

/**
 * Taps for upsampling 8 kHz audio to 24 kHz: 36 taps, Hamming window, cutoff
 * 4 kHz at 24 kHz, gain 3, from
 * scipy.signal.firwin(36, 4000, fs=24000, window='hamming') * 3.
 * Flat to 3 kHz, -6 dB at 4 kHz, -38 dB at 5 kHz, -60 dB at 5.8 kHz.
 */
static constexpr std::array<float, 36> INTERP_8K_24K_TAPS = {
    -0.002188058f, -0.005070217f, -0.003376155f, 0.004790125f,  0.013727125f,
    0.009695082f,  -0.013402705f, -0.036271820f, -0.024095765f, 0.031569694f,
    0.081988676f,  0.053076614f,  -0.069046761f, -0.182496858f, -0.124739524f,
    0.182733474f,  0.627604378f,  0.955502695f,  0.955502695f,  0.627604378f,
    0.182733474f,  -0.124739524f, -0.182496858f, -0.069046761f, 0.053076614f,
    0.081988676f,  0.031569694f,  -0.024095765f, -0.036271820f, -0.013402705f,
    0.009695082f,  0.013727125f,  0.004790125f,  -0.003376155f, -0.005070217f,
    -0.002188058f,
};

/**
 * Integer factor upsampler for 16-bit audio: each input sample is followed
 * by L - 1 zeros and the result goes through a low pass FIR at the output
 * rate. The taps carry the gain of L that zero stuffing takes away.
 * A class template, like Fir, so that its body stays in the header.
 */
template <size_t L, size_t N>
class Interpolator
{
public:
    /**
     * Constructor.
     *
     * @param taps: low pass FIR coefficients at the output rate, with gain L.
     */
    Interpolator(const std::array<float, N> &taps) : fir(taps)
    {
    }

    /**
     * Destructor.
     */
    ~Interpolator()
    {
    }

    /**
     * Upsample one input sample.
     *
     * @param input: input sample.
     * @param output: where to write the L output samples.
     */
    void operator()(const int16_t input, int16_t *output)
    {
        output[0] = saturate(fir((float)input));
        for (size_t i = 1; i < L; i++)
            output[i] = saturate(fir(0.0f));
    }

    /**
     * Clear the filter history.
     */
    void reset()
    {
        fir.reset();
    }

private:
    static int16_t saturate(const float value)
    {
        if (value > 32767.0f)
            return 32767;
        if (value < -32768.0f)
            return -32768;

        return (int16_t)value;
    }

    Fir<N> fir; ///< Low pass filter at the output rate.
};

#endif // INTERPOLATOR_H

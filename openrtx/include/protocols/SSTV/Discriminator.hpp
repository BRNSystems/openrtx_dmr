/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_DISCRIMINATOR_H
#define SSTV_DISCRIMINATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/dsp.h"
#include "core/fir.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace SSTV
{

/**
 * Frequency discriminator for SSTV audio: 24 kHz audio in, one estimate of
 * the instantaneous tone frequency per 8 kHz output sample. The audio's DC
 * level is removed first (an ADC may deliver unsigned samples), then it is
 * low-passed and decimated by three, mixed down by 1700 Hz (the centre of the
 * 1100-2300 Hz SSTV band), low-passed again, and the frequency is the phase
 * step between consecutive complex samples.
 */
class Discriminator
{
public:
    /**
     * Constructor.
     */
    Discriminator();

    /**
     * Destructor.
     */
    ~Discriminator();

    /**
     * Clear the filter history and the mixer phase.
     */
    void reset();

    /**
     * Process one input sample.
     *
     * @param input: audio sample at INPUT_RATE.
     * @param frequency: estimated tone frequency in Hz, written when a new
     * output sample is ready.
     * @return true when frequency holds a new value.
     */
    bool sample(const int16_t input, int16_t &frequency);

    static constexpr uint32_t INPUT_RATE = 24000; ///< Input rate, Hz.
    static constexpr uint32_t OUTPUT_RATE = 8000; ///< Output rate, Hz.

private:
    static constexpr size_t DECIMATION = INPUT_RATE / OUTPUT_RATE;
    static constexpr float CENTER = 1700.0f;
    static constexpr size_t LO_PERIOD = 80; ///< 1700 / 8000 = 17 / 80.

    static const std::array<float, 24> DECIMATOR_TAPS;
    static const std::array<float, 16> CHANNEL_TAPS;

    struct dcBlock dc;  ///< DC removal of the input.
    Fir<24> decimator;  ///< Anti-alias filter before decimation.
    Fir<16> channelI;   ///< Channel filter, in-phase.
    Fir<16> channelQ;   ///< Channel filter, quadrature.
    float loI;          ///< Local oscillator, in-phase.
    float loQ;          ///< Local oscillator, quadrature.
    float prevI;        ///< Previous filtered sample, in-phase.
    float prevQ;        ///< Previous filtered sample, quadrature.
    uint8_t decimPhase; ///< Input samples since the last output.
    uint8_t loStep;     ///< Mixer step, 0 to LO_PERIOD - 1.
};

} // namespace SSTV

#endif // SSTV_DISCRIMINATOR_H

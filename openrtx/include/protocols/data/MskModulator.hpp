/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSK_MODULATOR_H
#define MSK_MODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>

/**
 * Transmitter for 1200 baud MSK with tones of 1200 and 1800 Hz, audio at
 * 8 kHz (docs/specs/msk-id.md): the bits are the running XORs of those of
 * 1800 Hz, as MskFrameSync reads them.
 */
class MskModulator
{
public:
    /**
     * Constructor.
     *
     * @param bits: what to send, the first bit in the highest bit; has to
     * stay while the modulator is used.
     * @param count: number of bits.
     */
    MskModulator(const uint8_t *bits, const size_t count);

    /**
     * Destructor.
     */
    ~MskModulator();

    /**
     * Give the next audio samples.
     *
     * @param samples: filled with them.
     * @param count: samples wanted.
     * @return samples given, fewer at the end.
     */
    size_t read(int16_t *samples, const size_t count);

private:
    static constexpr float AMPLITUDE = 8000.0f;
    static constexpr uint8_t SAMPLES_3_BITS = 20;

    /// The phase counts in turns / 80: a sample is 12 of 1200 Hz, 18 of
    /// 1800 Hz.
    static constexpr uint8_t PHASE_TURN = 80;
    static constexpr uint8_t PHASE_LOW = 12;
    static constexpr uint8_t PHASE_HIGH = 18;

    const uint8_t *bits;
    const size_t count;
    size_t bit;    ///< Bit being sent.
    uint8_t third; ///< Thirds of samples into the bit, 20 a bit.
    uint8_t phase;
    bool last;     ///< Bit before.
};

#endif // MSK_MODULATOR_H

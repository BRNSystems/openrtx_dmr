/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSK_DEMODULATOR_H
#define MSK_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * First half of a receiver for 1200 baud MSK with tones of 1200 and 1800 Hz
 * in audio at 8 kHz (docs/specs/msk-id.md): the matched filter and the shift
 * by 1200 Hz. A bit of 1200 Hz then leaves the phase as it was, one of
 * 1800 Hz turns it half way round, so that at the end of each bit the sign
 * along one fixed direction is the running XOR of the bits of 1800 Hz.
 */
class MskDemodulator
{
public:
    /// Audio samples of three bits: a bit is not a whole number of them.
    static constexpr size_t SAMPLES_3_BITS = 20;

    /**
     * Shifted and filtered sample.
     */
    struct point {
        int16_t re; ///< In phase.
        int16_t im; ///< In quadrature.
    };

    /**
     * Constructor.
     */
    MskDemodulator();

    /**
     * Destructor.
     */
    ~MskDemodulator();

    /**
     * Take an audio sample.
     */
    void update(const int16_t sample);

    /**
     * @return number of samples taken so far, wrapping.
     */
    uint32_t now() const
    {
        return time;
    }

    /**
     * Output of a moment not long ago.
     *
     * @param when: a value now() had, at most HISTORY - 1 less than it.
     * @return the output after that many samples.
     */
    const struct point &at(const uint32_t when) const
    {
        return history[when % HISTORY];
    }

    /// Outputs kept: 40 bits and the time to choose among neighbours.
    static constexpr size_t HISTORY = 512;

private:
    static constexpr size_t TAPS = 13; ///< Two bits.
    static constexpr float SAMPLE_RATE = 8000.0f;
    static constexpr float LOW_TONE = 1200.0f;
    static constexpr float CENTRE = 1500.0f;

    std::array<struct point, HISTORY> history;
    std::array<float, TAPS> tapRe; ///< Band pass at the centre, one-sided.
    std::array<float, TAPS> tapIm;
    std::array<float, SAMPLES_3_BITS> shiftRe; ///< Three turns at 1200 Hz.
    std::array<float, SAMPLES_3_BITS> shiftIm;
    std::array<int16_t, TAPS> line;            ///< Last audio samples, a ring.
    uint32_t time;
    uint8_t linePos;
    uint8_t shiftPos;
};

#endif // MSK_DEMODULATOR_H

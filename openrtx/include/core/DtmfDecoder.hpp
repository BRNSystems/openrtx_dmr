/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DTMF_DECODER_H
#define DTMF_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/goertzel.hpp"

/**
 * Decoder of DTMF digits (ITU-T Q.23, docs/specs/dtmf-rx.md) in FM receive
 * audio at 8 kHz. Every 10 ms it looks for one tone of each group in the last
 * 30 ms; the same pair in three looks in a row is a digit, until it is gone for
 * two looks. Digits less than GAP_MS apart belong together.
 */
class DtmfDecoder
{
public:
    static constexpr size_t DIGITS_MAX = 11; ///< Digits kept, the last ones.

    /**
     * Constructor.
     */
    DtmfDecoder();

    /**
     * Destructor.
     */
    ~DtmfDecoder();

    /**
     * Forget what was heard so far.
     */
    void reset();

    /**
     * Take received samples.
     *
     * @param samples: audio at 8 kHz.
     * @param count: number of samples.
     * @return true if a digit was added in these samples, see digits().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last digits heard, NUL terminated.
     */
    const char *digits() const
    {
        return heard.data();
    }

private:
    /**
     * Look for a digit in the block.
     *
     * @return the digit, or NUL.
     */
    char findDigit();

    /**
     * Take the result of a look.
     *
     * @param found: digit seen, or NUL.
     * @return true if it is a new digit.
     */
    bool step(const char found);

    /**
     * Add a digit; the oldest one goes when there are too many.
     */
    void add(const char digit);

    static constexpr size_t TONES = 8;       ///< Four of each group.
    static constexpr size_t GROUP = 4;
    static constexpr size_t SAMPLE_RATE = 8000;
    static constexpr size_t HOP = 80;        ///< Samples between looks, 10 ms.
    static constexpr size_t BLOCK = 240;     ///< Samples of a look, 30 ms.
    static constexpr uint8_t LOOKS_MIN = 3;  ///< Looks that make a digit.
    static constexpr uint8_t MISSES_END = 2; ///< Looks without it that end it.
    static constexpr uint16_t GAP_MS = 2000; ///< Pause that starts anew.
    static constexpr float MIN_LEVEL = 200.0f; ///< Quietest block, RMS.

    /// Least part of the power of a block that has to be in the two tones.
    static constexpr float MIN_PURITY = 0.62f;
    /// The stronger tone has at most this many times the power of the other:
    /// receivers with de-emphasis and senders without make a slope.
    static constexpr float MAX_TWIST = 10.0f;
    /// A tone has at least this many times the power of the others in its group.
    static constexpr float MIN_LEAD = 5.0f;

    static const std::array<float, TONES> COEFFS;

    Goertzel<TONES> goertzel;
    std::array<int16_t, BLOCK> block; ///< The newest samples at the end.
    std::array<int16_t, BLOCK> windowed;
    std::array<char, DIGITS_MAX + 1> heard;
    size_t filled;    ///< New samples in the block, up to a hop.
    uint16_t quietMs; ///< Time since the last digit ended.
    uint8_t looks;    ///< Looks that found the digit.
    uint8_t misses;   ///< Looks since that did not.
    char current;     ///< Digit seen now, or NUL.
};

#endif // DTMF_DECODER_H

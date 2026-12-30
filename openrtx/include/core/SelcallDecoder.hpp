/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SELCALL_DECODER_H
#define SELCALL_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/goertzel.hpp"
#include "core/selcall.h"

/**
 * Decoder of 5-tone IDs (docs/specs/selcall.md) in FM receive audio at
 * 8 kHz. Every 10 ms it looks for the strongest tone of the standard in the
 * last 20 ms. Five tones in a row, each of about the right length, then
 * something else, are an ID.
 */
class SelcallDecoder
{
public:
    /**
     * Constructor.
     *
     * @param standard: enum selcallStd.
     */
    explicit SelcallDecoder(const uint8_t standard);

    /**
     * Destructor.
     */
    ~SelcallDecoder();

    /**
     * Forget what was heard so far.
     */
    void reset();

    /**
     * Take received samples.
     *
     * @param samples: audio at 8 kHz.
     * @param count: number of samples.
     * @return true if an ID ended in these samples, see id().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last ID, SELCALL_DIGITS characters and a NUL; empty before
     * the first.
     */
    const char *id() const
    {
        return lastId.data();
    }

private:
    /**
     * Look for a tone in the block.
     *
     * @return its index in the tone table of the standard, or NO_TONE.
     */
    int8_t findTone();

    /**
     * Take the result of a look.
     *
     * @param found: index of the tone, or NO_TONE.
     * @return true if it ended an ID.
     */
    bool step(const int8_t found);

    /**
     * End the tone being heard: a digit, or nothing of ours.
     */
    void endTone();

    static constexpr size_t SAMPLE_RATE = 8000;
    static constexpr size_t HOP = 80;        ///< Samples between looks, 10 ms.
    static constexpr size_t BLOCK = 160;     ///< Samples of a look, 20 ms.
    static constexpr int8_t NO_TONE = -1;
    static constexpr uint8_t MISSES_MAX = 2; ///< Looks without the tone.
    static constexpr float MIN_LEVEL = 200.0f; ///< Quietest block, RMS.

    /// Least part of the power of a block that has to be in the tone. A tone
    /// 1 % off its frequency keeps 0.43 of it at 2600 Hz.
    static constexpr float MIN_PURITY = 0.36f;

    static std::array<float, SELCALL_TONES>
    coefficients(const uint8_t standard);

    const std::array<float, SELCALL_TONES> coeffs; ///< Goertzel refers to it.
    Goertzel<SELCALL_TONES> goertzel;
    std::array<int16_t, BLOCK> block; ///< The newest samples at the end.
    std::array<char, SELCALL_DIGITS + 1> digits; ///< Heard so far.
    std::array<char, SELCALL_DIGITS + 1> lastId;
    size_t filled;    ///< New samples in the block, up to a hop.
    uint8_t minLooks; ///< Looks of the shortest tone taken, 0: decoder off.
    uint8_t maxLooks; ///< ... and of the longest.
    uint8_t looks;    ///< Looks that found the tone being heard.
    uint8_t misses;   ///< Looks since that did not.
    uint8_t count;    ///< Digits heard so far.
    int8_t tone;      ///< Tone being heard, or NO_TONE.
    int8_t lastDigit; ///< Digit before, that a repeat tone stands for.
};

#endif // SELCALL_DECODER_H

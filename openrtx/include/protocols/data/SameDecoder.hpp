/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAME_DECODER_H
#define SAME_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/same.h"

/**
 * Receiver of the headers of weather alerts in FM audio
 * (docs/specs/weather-alerts.md).
 */
class SameDecoder
{
public:
    /**
     * Constructor.
     */
    SameDecoder();

    /**
     * Destructor.
     */
    ~SameDecoder();

    /**
     * Take received samples.
     *
     * @param samples: audio at 8 kHz.
     * @param count: number of samples.
     * @return true if a new header is there, see header().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last header, valid and NUL terminated; empty before the
     * first.
     */
    const char *header() const
    {
        return last.data();
    }

    /**
     * @return true if the last header came the same twice, or as the
     * majority of three.
     */
    bool isSure() const
    {
        return sure;
    }

private:
    static constexpr float SAMPLE_RATE = 8000.0f;
    static constexpr float BIT_SAMPLES = SAMPLE_RATE * 0.00192f;
    static constexpr float MARK_HZ = 2083.3f;  ///< A 1.
    static constexpr float SPACE_HZ = 1562.5f; ///< A 0.
    static constexpr size_t WINDOW = 15;       ///< Samples of the filters.
    static constexpr size_t BURSTS = 3;        ///< Times a header is sent.
    static constexpr float LOOP_GAIN = 0.1f;   ///< Of the bit timing.
    static constexpr uint8_t START_ERRORS = 2; ///< Wrong bits in ZCZC.
    static constexpr uint8_t BAD_CHARS = 3;    ///< One after the other: noise.
    static constexpr uint32_t WAIT_SAMPLES = 7 * 8000; ///< For another burst.

    using Text = std::array<char, SAME_HEADER_MAX + 1>;

    /**
     * Filter for one tone over the last WINDOW samples.
     */
    struct Tone {
        float stepRe; ///< Turn in one sample.
        float stepIm;
        float endRe;  ///< Turn in WINDOW samples.
        float endIm;
        float re;     ///< Output.
        float im;
    };

    /**
     * Set a filter up.
     */
    static void initTone(struct Tone &tone, const float frequency);

    /**
     * Move a filter on by a sample.
     *
     * @return the power of its tone.
     */
    static float filter(struct Tone &tone, const float in, const float out);

    /**
     * Take a sample.
     *
     * @return true with a new header.
     */
    bool sample(const float in);

    /**
     * Take a bit.
     *
     * @return true with a new header.
     */
    bool takeBit(const bool bit);

    /**
     * Take a character of a burst.
     *
     * @return true if it was the last.
     */
    bool takeChar(const char c);

    /**
     * Compare the bursts after one ended.
     *
     * @return true with a new header.
     */
    bool endBurst();

    /**
     * Give up waiting for more bursts: take any valid one.
     *
     * @return true with a new header.
     */
    bool takeAny();

    /**
     * Take a header if it is valid and not the last one again.
     *
     * @return true if it is new.
     */
    bool accept(const Text &text, const bool isSure);

    std::array<Text, BURSTS> bursts; ///< As received, filled up with NULs.
    Text last;                       ///< Last header taken.
    std::array<float, WINDOW> line;  ///< Last samples, a ring.
    struct Tone mark;
    struct Tone space;
    float phase;       ///< Place in the bit, 0 to 1, the middle at 0.5.
    uint32_t shift;    ///< Last 32 bits, the newest highest.
    uint32_t waited;   ///< Samples since the last burst.
    size_t linePos;    ///< Oldest sample of the line.
    size_t burstCount; ///< Bursts in the list.
    size_t length;     ///< Characters of the burst being received.
    size_t end;        ///< Its length, once known.
    uint8_t charBits;  ///< Bits of the character being received.
    uint8_t badChars;  ///< Impossible characters one after the other.
    bool level;        ///< Last output of the filters.
    bool receiving;    ///< Inside a burst.
    bool sure;         ///< See isSure().
};

#endif // SAME_DECODER_H

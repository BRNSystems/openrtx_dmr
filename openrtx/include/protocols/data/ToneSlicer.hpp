/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TONE_SLICER_H
#define TONE_SLICER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Bits of an audio signal that sends one of two tones for each bit: a sliding
 * filter per tone, the stronger one is the bit, and a phase-locked loop on
 * the changes that finds the middle of the bits. For the 8 kHz audio of FM:
 * SAME (docs/specs/weather-alerts.md), DSC and ATIS (docs/specs/marine.md).
 */
class ToneSlicer
{
public:
    static constexpr float SAMPLE_RATE = 8000.0f; ///< Of the audio, Hz.
    static constexpr uint8_t WINDOW_MAX = 16;     ///< Longest filters.

    /**
     * Constructor.
     *
     * @param mark: tone of a 1, Hz.
     * @param space: tone of a 0, Hz.
     * @param bitSamples: length of a bit in samples.
     * @param window: samples the filters look at, about a bit, at most
     * WINDOW_MAX.
     */
    ToneSlicer(const float mark, const float space, const float bitSamples,
               const uint8_t window);

    /**
     * Destructor.
     */
    ~ToneSlicer();

    /**
     * Take a sample.
     *
     * @return true if a bit ended, see bit().
     */
    bool update(const float in);

    /**
     * @return the last bit.
     */
    bool bit() const
    {
        return level;
    }

private:
    static constexpr float LOOP_GAIN = 0.1f; ///< Of the bit timing.

    /**
     * Filter for one tone over the last samples.
     */
    struct Tone {
        float stepRe; ///< Turn in one sample.
        float stepIm;
        float endRe;  ///< Turn over the whole filter.
        float endIm;
        float re;     ///< Output.
        float im;
    };

    /**
     * Set a filter up.
     */
    void initTone(struct Tone &tone, const float frequency) const;

    /**
     * Move a filter on by a sample.
     *
     * @return the power of its tone.
     */
    static float filter(struct Tone &tone, const float in, const float out);

    std::array<float, WINDOW_MAX> line; ///< Last samples, a ring.
    struct Tone markTone;
    struct Tone spaceTone;
    const float step;     ///< Part of a bit in a sample.
    float phase;          ///< Place in the bit, 0 to 1, the middle at 0.5.
    const uint8_t window; ///< Samples of the filters.
    uint8_t linePos;      ///< Oldest sample of the line.
    bool level;           ///< Last output of the filters.
};

#endif // TONE_SLICER_H

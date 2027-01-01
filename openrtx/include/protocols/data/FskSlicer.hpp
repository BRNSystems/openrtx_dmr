/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FSK_SLICER_H
#define FSK_SLICER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "core/dsp.h"
#include "protocols/M17/Correlator.hpp"
#include "protocols/M17/Synchronizer.hpp"

/**
 * Receiver for the bits of two level FSK: finds a syncword in the baseband by
 * correlation, takes the bit clock and the levels from it and slices the bits
 * that follow, until release().
 *
 * @tparam SYNC_BITS: bits of the syncword.
 * @tparam SAMPLES_PER_BIT: samples of a bit.
 */
template <size_t SYNC_BITS, size_t SAMPLES_PER_BIT>
class FskSlicer
{
public:
    /**
     * What a sample brought.
     */
    enum class Event : uint8_t {
        NONE, ///< Nothing.
        SYNC, ///< The syncword: its bits come now.
        ZERO, ///< A bit, 0.
        ONE,  ///< A bit, 1.
    };

    /**
     * Constructor.
     *
     * @param syncword: its bits as +1 and -1.
     * @param maxWrong: bits of it that may be wrong.
     */
    FskSlicer(const std::array<int8_t, SYNC_BITS> &syncword,
              const size_t maxWrong)
        : synchronizer(std::array<int8_t, SYNC_BITS>(syncword))
        , sync(syncword)
        , maxWrong(maxWrong)
    {
        reset();
    }

    /**
     * Destructor.
     */
    ~FskSlicer()
    {
    }

    /**
     * Forget everything received.
     */
    void reset()
    {
        correlator.reset();
        synchronizer.reset();
        dsp_resetState(dc);
        strength = 0;
        filled = 0;
        high = 0;
        low = 0;
        phase = 0;
        inverted = false;
        locked = false;
    }

    /**
     * Process a sample.
     *
     * @param input: sample, of either polarity and with any offset.
     * @return what it brought.
     */
    Event update(const int16_t input)
    {
        const int16_t sample = dsp_dcBlockFilter(&dc, input);
        const bool found = search(sample);

        // The peak was one of the last samples: the next bit is still to come
        if (!locked || (correlator.sampleIndex() != phase))
            return found ? Event::SYNC : Event::NONE;

        return slice(sample) ? Event::ONE : Event::ZERO;
    }

    /**
     * Look for a syncword again.
     */
    void release()
    {
        locked = false;
        synchronizer.reset();
    }

    /**
     * @return true from a syncword until release().
     */
    bool isLocked() const
    {
        return locked;
    }

private:
    static constexpr size_t SYNC_SAMPLES = SYNC_BITS * SAMPLES_PER_BIT;
    /// Part of the correlation of a perfect syncword that is enough, percent.
    static constexpr int32_t THRESHOLD = 75;
    static constexpr int32_t LEVEL_SHIFT = 5; ///< Following the levels.

    /**
     * Look for a syncword with a new sample.
     *
     * @return true if there is one.
     */
    bool search(const int16_t sample)
    {
        const size_t oldest = (correlator.index() + 1) % SYNC_SAMPLES;
        strength -= abs(correlator.data()[oldest]);
        strength += abs(sample);
        correlator.sample(sample);

        if (filled < SYNC_SAMPLES)
            filled++;
        if (locked || (filled < SYNC_SAMPLES))
            return false;

        const int32_t perfect = strength
                              / static_cast<int32_t>(SAMPLES_PER_BIT);
        const int32_t threshold = perfect * THRESHOLD / 100;
        const int8_t found = synchronizer.update(correlator, threshold,
                                                 -threshold);
        if (found == 0)
            return false;

        phase = static_cast<uint8_t>(synchronizer.samplingIndex());
        inverted = (found < 0);
        const auto levels = correlator.maxDeviation(phase);
        high = levels.first * (1 << LEVEL_SHIFT);
        low = levels.second * (1 << LEVEL_SHIFT);
        locked = (wrongBits() <= maxWrong);
        return locked;
    }

    /**
     * @return bits of the syncword received that are wrong.
     */
    size_t wrongBits()
    {
        // The last sample taken at the phase is that of the last bit
        const size_t since =
            (correlator.sampleIndex() + SAMPLES_PER_BIT - phase)
            % SAMPLES_PER_BIT;
        size_t at = correlator.index() + SYNC_SAMPLES - since;
        size_t wrong = 0;

        for (size_t i = SYNC_BITS; i > 0; i--) {
            const bool above = isAbove(correlator.data()[at % SYNC_SAMPLES]);
            if ((above != inverted) != (sync[i - 1] > 0))
                wrong++;
            at += SYNC_SAMPLES - SAMPLES_PER_BIT;
        }

        return wrong;
    }

    bool isAbove(const int16_t sample) const
    {
        return (sample * (1 << (LEVEL_SHIFT + 1))) > (high + low);
    }

    /**
     * Take a bit from its middle sample.
     */
    bool slice(const int16_t sample)
    {
        const bool above = isAbove(sample);
        int32_t &level = above ? high : low;
        level += sample - (level >> LEVEL_SHIFT);

        return above != inverted;
    }

    Correlator<SYNC_BITS, SAMPLES_PER_BIT> correlator;
    Synchronizer<SYNC_BITS, SAMPLES_PER_BIT> synchronizer;
    std::array<int8_t, SYNC_BITS> sync;
    size_t maxWrong;  ///< Wrong bits a syncword may have.
    struct dcBlock dc;
    int32_t strength; ///< Sum of the correlator's samples, without sign.
    int32_t high;     ///< Level of the higher frequency, times 2^LEVEL_SHIFT.
    int32_t low;      ///< Level of the lower one, likewise.
    size_t filled;    ///< Samples in the correlator, up to all of it.
    uint8_t phase;    ///< Index of the middle sample of a bit.
    bool inverted;    ///< The lower frequency is a 1.
    bool locked;      ///< Slicing bits.
};

#endif // FSK_SLICER_H

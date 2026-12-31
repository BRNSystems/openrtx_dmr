/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RS41_DEMODULATOR_H
#define RS41_DEMODULATOR_H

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
#include "protocols/data/rs41.h"

/**
 * Receiver for the RS41 radiosonde (docs/specs/radiosonde.md): finds the
 * header of a frame in the baseband, then slices its bits.
 */
class Rs41Demodulator
{
public:
    static constexpr uint32_t SAMPLE_RATE = 24000; ///< Of the baseband.

    /**
     * Constructor.
     */
    Rs41Demodulator();

    /**
     * Destructor.
     */
    ~Rs41Demodulator();

    /**
     * Forget everything received.
     */
    void reset();

    /**
     * Process baseband samples, less than a frame at a time.
     *
     * @param samples: samples at SAMPLE_RATE, of either polarity.
     * @param count: number of them.
     * @param data: filled when a frame was read.
     * @return true if data is new.
     */
    bool update(const int16_t *samples, const size_t count,
                struct sondeData *data);

    /**
     * @return true while a frame is being received.
     */
    bool isLocked() const
    {
        return locked;
    }

private:
    static constexpr size_t SAMPLES_PER_BIT = SAMPLE_RATE / 4800;
    static constexpr size_t SYNC_BITS = RS41_HEADER_BYTES * 8;
    static constexpr size_t SYNC_SAMPLES = SYNC_BITS * SAMPLES_PER_BIT;
    /// Part of the correlation of a perfect header that is enough, percent.
    static constexpr int32_t SYNC_THRESHOLD = 75;
    static constexpr int32_t LEVEL_SHIFT = 5; ///< Following the levels.

    /**
     * The header as symbols, +1 and -1.
     */
    static std::array<int8_t, SYNC_BITS> syncword();

    /**
     * Look for a header with a new sample.
     */
    void search(const int16_t sample);

    /**
     * Take a bit of a frame from its middle sample.
     *
     * @return true if the frame is complete.
     */
    bool slice(const int16_t sample);

    Correlator<SYNC_BITS, SAMPLES_PER_BIT> correlator;
    Synchronizer<SYNC_BITS, SAMPLES_PER_BIT> synchronizer;
    struct dcBlock dc;
    int32_t strength; ///< Sum of the correlator's samples, without sign.
    int32_t high;     ///< Level of the higher frequency, times 2^LEVEL_SHIFT.
    int32_t low;      ///< Level of the lower one, likewise.
    size_t filled;    ///< Samples in the correlator, up to all of it.
    size_t bits;      ///< Bits of the frame received.
    size_t length;    ///< Bytes of the frame, once known.
    uint8_t phase;    ///< Index of the middle sample of a bit.
    bool inverted;    ///< The lower frequency is a 1.
    bool locked;      ///< Receiving a frame.
    std::array<uint8_t, RS41_LONG_BYTES> frame;
};

#endif // RS41_DEMODULATOR_H

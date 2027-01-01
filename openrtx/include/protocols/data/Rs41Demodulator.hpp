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

#include "protocols/data/FskSlicer.hpp"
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
        return slicer.isLocked();
    }

private:
    static constexpr size_t SAMPLES_PER_BIT = SAMPLE_RATE / 4800;
    static constexpr size_t SYNC_BITS = RS41_HEADER_BYTES * 8;

    /**
     * The header as symbols, +1 and -1.
     */
    static std::array<int8_t, SYNC_BITS> syncword();

    /**
     * Put the next bit into the frame.
     *
     * @return true if the frame is complete.
     */
    bool takeBit(const bool bit);

    FskSlicer<SYNC_BITS, SAMPLES_PER_BIT> slicer;
    size_t bits;   ///< Bits of the frame received.
    size_t length; ///< Bytes of the frame, once known.
    std::array<uint8_t, RS41_LONG_BYTES> frame;
};

#endif // RS41_DEMODULATOR_H

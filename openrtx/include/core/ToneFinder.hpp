/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TONE_FINDER_H
#define TONE_FINDER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/goertzel.hpp"

/**
 * Finds the strongest steady tone in 8 kHz audio, under speech too
 * (docs/specs/rx-filter.md).
 */
class ToneFinder
{
public:
    /**
     * Constructor.
     */
    ToneFinder();

    /**
     * Destructor.
     */
    ~ToneFinder();

    /**
     * Look at audio.
     *
     * @param samples: samples at 8 kHz.
     * @param count: their number.
     * @return true if a new result is ready, once a second.
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return frequency of the tone of the last second in Hz, 0 without one.
     */
    float frequency() const;

private:
    /**
     * Add the powers of a finished block to those of this second.
     */
    void takeBlock();

    /**
     * Look for the tone in the powers of this second, and start the next.
     */
    void decide();

    /**
     * Start a new second.
     */
    void reset();

    static constexpr size_t BINS = 55;           ///< Frequencies looked at.
    static constexpr size_t FIRST_BIN = 6;       ///< The first, 300 Hz.
    static constexpr size_t BLOCK_SAMPLES = 160; ///< 20 ms, 50 Hz a bin.
    static constexpr size_t BLOCKS = 50;         ///< Blocks of a second.
    static constexpr float BIN_HZ = 50.0f;       ///< Between two bins.

    std::array<float, BINS> coeffs;              ///< Of the Goertzel filters.
    Goertzel<BINS> bins;           ///< The frequencies of this block.
    std::array<float, BINS> sum;   ///< Power of this second.
    std::array<float, BINS> least; ///< Smallest power of a block.
    float found;                   ///< Result, Hz.
    size_t samplesIn;              ///< Samples of this block.
    size_t blocksIn;               ///< Blocks of this second.
};

#endif // TONE_FINDER_H

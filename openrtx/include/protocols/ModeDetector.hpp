/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MODE_DETECTOR_H
#define MODE_DETECTOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/fir.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Finds out which digital mode is received, docs/specs/all-modes.md: looks for
 * the sync words of all of them at once in the discriminator at 24 kHz. Level,
 * polarity and a frequency error do not matter. It decodes nothing.
 */
class ModeDetector
{
public:
    /**
     * What was found.
     */
    enum class Signal : uint8_t {
        NONE = 0,
        DMR,
        P25,
        DSTAR,
        YSF,
        NXDN_4800,
        NXDN_9600,
        M17,
        COUNT, ///< Number of signals, not a signal.
    };

    /**
     * Constructor.
     */
    ModeDetector();

    /**
     * Destructor.
     */
    ~ModeDetector();

    /**
     * Forget the signal.
     */
    void reset();

    /**
     * Take a sample.
     *
     * @param raw: discriminator sample at 24 kHz.
     * @return the mode found with it, NONE for most samples.
     */
    Signal sample(const int16_t raw);

private:
    static constexpr size_t PATTERNS = 12;    ///< Sync words.
    static constexpr size_t MAX_SYMBOLS = 24; ///< Of the longest sync word.
    static constexpr size_t STRIDE = 5;       ///< Samples a symbol, 4800/s.
    static constexpr size_t STRIDE_SLOW = 10; ///< The same at 2400/s.
    static constexpr size_t MEMORY = MAX_SYMBOLS * STRIDE;
    static constexpr size_t SMOOTH = 5;       ///< Samples averaged at 2400/s.
    static constexpr size_t HITS = 24;        ///< Of short sync words, kept.
    static constexpr size_t SIGNALS = static_cast<size_t>(Signal::COUNT);

    using window_t = std::array<int16_t, 2 * MEMORY>;

    /**
     * Follows the likeness of a signal through its peak.
     */
    struct Peak {
        float best;  ///< Quality at the peak, 0: below the threshold.
        uint32_t at; ///< Its sample.
    };

    /**
     * A short sync word, which alone may be chance.
     */
    struct Hit {
        uint32_t at;   ///< Sample.
        Signal signal; ///< Whose.
        uint8_t chain; ///< Sync words in a row, this one the last.
    };

    /**
     * Of the last samples at symbol distance, the newest first.
     */
    struct Sum {
        int32_t value; ///< Of the samples.
        int64_t power; ///< Of their squares.
    };

    using sums_t = std::array<Sum, MAX_SYMBOLS>;

    /**
     * Sums of the last 1, 2, ... samples, for sync words of any length.
     */
    static void sumUp(const int16_t *x, const size_t stride, const size_t count,
                      sums_t &sums);

    /**
     * Compare the last samples with a sync word.
     *
     * @param pattern: index of the sync word.
     * @param x: the newest sample.
     * @param stride: samples a symbol.
     * @param sums: of these samples.
     * @return the squared correlation, 0 to 1; 0 when it is too low.
     */
    float quality(const size_t pattern, const int16_t *x, const size_t stride,
                  const sums_t &sums) const;

    /**
     * Compare the last samples with all sync words.
     */
    Signal compare();

    /**
     * Take a sync word that has passed.
     */
    Signal takePeak(const Signal signal, const uint32_t at);

    std::array<std::array<int8_t, MAX_SYMBOLS>, PATTERNS> symbols;
    Fir<21> filter;                  ///< Low pass for 4800 symbols/s.
    window_t fast;                   ///< Last samples, twice.
    window_t slow;                   ///< The same, smoothed for 2400/s.
    sums_t fastSums;                 ///< Of fast; not on the small stack.
    sums_t slowSums;                 ///< Of slow.
    std::array<Peak, SIGNALS> peaks; ///< Of each signal.
    std::array<Hit, HITS> hits;      ///< Newest before nextHit.
    size_t pos;                      ///< Oldest sample.
    size_t nextHit;                  ///< Place of the next hit.
    uint32_t now;                    ///< Samples taken.
};

#endif // MODE_DETECTOR_H

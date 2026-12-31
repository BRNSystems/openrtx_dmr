/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SYMBOL_SYNC_H
#define SYMBOL_SYNC_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Finds known symbols in a baseband by their normalised correlation, which
 * does not depend on the level, the polarity or a DC offset: no DC filter and
 * no signal meter are needed before it. A peak also gives the place of the
 * symbols to a fraction of a sample, their level and the offset.
 *
 * @tparam SYMBOLS: symbols of a pattern.
 * @tparam SPS: samples per symbol.
 */
template <size_t SYMBOLS, size_t SPS>
class SymbolSync
{
public:
    using pattern_t = std::array<int8_t, SYMBOLS>;

    /**
     * What a pattern looks like in the last samples.
     */
    struct Fit {
        float quality; ///< Correlation squared, 0 to 1.
        float gain;    ///< Level of a unit symbol, negative if inverted.
        float offset;  ///< Level of a symbol of zero.
    };

    /**
     * Constructor.
     */
    SymbolSync()
    {
        reset();
    }

    /**
     * Destructor.
     */
    ~SymbolSync()
    {
    }

    /**
     * Forget all samples.
     */
    void reset()
    {
        memory.fill(0.0f);
        pos = 0;
        clearPeak();
    }

    /**
     * Forget the peak being followed, for another pattern to look for.
     */
    void clearPeak()
    {
        best = { 0.0f, 0.0f, 0.0f };
        before = 0.0f;
        last = 0.0f;
        rising = false;
    }

    /**
     * Take a sample and look for a pattern that ends with it.
     *
     * @param value: baseband sample.
     * @param pattern: symbols to look for.
     * @param threshold: least quality of a match.
     * @return true if the sample before this one was a peak: see peak() and
     * elapsed().
     */
    bool update(const float value, const pattern_t &pattern,
                const float threshold)
    {
        push(value);
        return follow(fit(pattern), threshold);
    }

    /**
     * Take a sample without looking for anything.
     */
    void push(const float value)
    {
        // Twice, for the last ones to be in one piece
        memory[pos] = value;
        memory[pos + LENGTH] = value;
        pos = (pos + 1) % LENGTH;
    }

    /**
     * Compare the last samples with a pattern.
     *
     * @param pattern: symbols, the last at the newest sample.
     */
    Fit fit(const pattern_t &pattern) const
    {
        const float *x = &memory[pos + SPS - 1];
        float sumX = 0.0f;
        float sumXX = 0.0f;
        float sumXP = 0.0f;
        int32_t sumP = 0;
        int32_t sumPP = 0;

        for (size_t i = 0; i < SYMBOLS; i++) {
            const float v = x[i * SPS];
            sumX += v;
            sumXX += v * v;
            sumXP += v * pattern[i];
            sumP += pattern[i];
            sumPP += pattern[i] * pattern[i];
        }

        const float n = static_cast<float>(SYMBOLS);
        const float meanP = sumP / n;
        const float varP = sumPP - (sumP * meanP);
        const float varX = sumXX - (sumX * sumX / n);
        const float cov = sumXP - (sumX * meanP);
        if ((varX <= 0.0f) || (varP <= 0.0f))
            return { 0.0f, 0.0f, 0.0f };

        const float gain = cov / varP;
        return { cov * gain / varX, gain, (sumX / n) - (gain * meanP) };
    }

    /**
     * @return the match at the last peak.
     */
    const Fit &peak() const
    {
        return best;
    }

    /**
     * @return samples from the last symbol of the pattern to the newest
     * sample, valid when update() returned true: 0.5 to 1.5.
     */
    float elapsed() const
    {
        return 1.0f - fraction;
    }

private:
    static constexpr size_t LENGTH = SYMBOLS * SPS;

    /**
     * Follow the quality through a peak.
     */
    bool follow(const Fit &now, const float threshold)
    {
        const float previous = last;
        last = now.quality;

        if (now.quality >= previous) {
            if (now.quality >= threshold) {
                best = now;
                before = previous;
                rising = true;
            }
            return false;
        }

        if (rising == false)
            return false;

        // The top of the parabola through the three values around the peak
        rising = false;
        const float bend = before - (2.0f * best.quality) + now.quality;
        fraction = (bend < 0.0f) ? (0.5f * (before - now.quality) / bend) :
                                   0.0f;
        return true;
    }

    std::array<float, 2 * LENGTH> memory; ///< Last samples, twice.
    size_t pos;                           ///< Oldest sample.
    Fit best;                             ///< Match at the peak.
    float before;                         ///< Quality before the peak.
    float last;                           ///< Quality at the last sample.
    float fraction = 0.0f;                ///< Peak after its sample, samples.
    bool rising;                          ///< A peak may be next.
};

#endif // SYMBOL_SYNC_H

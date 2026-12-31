/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SYMBOL_CLOCK_H
#define SYMBOL_CLOCK_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

/**
 * Takes the value of each symbol out of a baseband, between two samples where
 * needed, once a SymbolSync has said where they are.
 */
class SymbolClock
{
public:
    /**
     * Constructor.
     *
     * @param sps: samples per symbol.
     */
    explicit SymbolClock(const float sps) : period(sps), next(sps), old(0.0f)
    {
    }

    /**
     * Destructor.
     */
    ~SymbolClock()
    {
    }

    /**
     * Start from a known symbol.
     *
     * @param elapsed: samples from it to the newest sample.
     * @param newest: the newest sample.
     */
    void start(const float elapsed, const float newest)
    {
        next = period - elapsed;
        old = newest;
    }

    /**
     * Move the clock.
     *
     * @param samples: how much later the symbols are.
     */
    void adjust(const float samples)
    {
        next += samples;
    }

    /**
     * Take a sample.
     *
     * @param value: baseband sample.
     * @param symbol: set to the value of a symbol.
     * @return true if there was a symbol since the last sample.
     */
    bool update(const float value, float &symbol)
    {
        const float previous = old;
        old = value;
        next -= 1.0f;
        if (next > 0.0f)
            return false;

        symbol = value + (next * (value - previous));
        next += period;
        return true;
    }

    /**
     * @return samples from the last symbol to the newest sample.
     */
    float elapsed() const
    {
        return period - next;
    }

private:
    float period; ///< Samples per symbol.
    float next;   ///< Samples from the newest one to the next symbol.
    float old;    ///< The newest sample.
};

#endif // SYMBOL_CLOCK_H

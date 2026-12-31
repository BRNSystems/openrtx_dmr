/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOW_SHELF_H
#define LOW_SHELF_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>

/**
 * First order filter lowering what is below a corner frequency, for a
 * transmitter that sends low frequencies with more deviation than the rest.
 */
class LowShelf
{
public:

    /**
     * Constructor.
     *
     * @param excess: gain of the transmitter at low frequencies over that at
     * high ones, which the filter takes back.
     * @param corner: corner frequency, in Hz.
     * @param rate: sample rate, in Hz.
     */
    LowShelf(const float excess, const uint32_t corner, const uint32_t rate)
        : cut(1.0f - (1.0f / excess))
        , step(TWO_PI * corner / (rate + (TWO_PI * corner)))
        , low(0.0f)
    {
    }

    /**
     * Destructor.
     */
    ~LowShelf() { }

    /**
     * Perform one step of the filter.
     *
     * @param input: input value for the current time step.
     * @return filter output.
     */
    float operator()(const float input)
    {
        low += step * (input - low);
        return input - (cut * low);
    }

    /**
     * Reset history, clearing the memory of past values.
     */
    void reset()
    {
        low = 0.0f;
    }

private:

    static constexpr float TWO_PI = 6.2831853f;

    float cut;  ///< Part of the low frequencies taken away.
    float step; ///< Of the low pass filter.
    float low;  ///< Its output: the low frequencies.
};

#endif // LOW_SHELF_H

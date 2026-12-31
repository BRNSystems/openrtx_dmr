/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_SHAPER_H
#define DSTAR_SHAPER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/fir.hpp"
#include "protocols/DSTAR/Constants.hpp"

namespace DSTAR
{

/**
 * Turns bits into the frequency of the transmitter, at 48 kHz: GMSK.
 */
class Shaper
{
public:
    static constexpr size_t SPS = 10; ///< Samples per bit.

    /**
     * Constructor.
     */
    Shaper();

    /**
     * Destructor.
     */
    ~Shaper();

    /**
     * Take the next bit; SPS calls of output() follow.
     *
     * @param level: 1 for a one, -1 for a zero, 0 after the end.
     */
    void input(const int8_t level);

    /**
     * @return the next sample, Hz.
     */
    float output();

private:
    InterpolatingFir<30, SPS> filter; ///< Of a bit, 3 bits long.
    size_t phase;                     ///< Next output of the filter.
};

} // namespace DSTAR

#endif // DSTAR_SHAPER_H

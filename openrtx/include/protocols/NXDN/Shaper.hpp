/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_SHAPER_H
#define NXDN_SHAPER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/fir.hpp"
#include "protocols/NXDN/Constants.hpp"

namespace NXDN
{

/**
 * Turns symbols into the frequency of the transmitter, at 48 kHz, with the
 * transmit filter and the deviation of the standard.
 */
class Shaper
{
public:
    /**
     * Constructor.
     *
     * @param rate: symbol rate to send.
     */
    explicit Shaper(const Rate rate);

    /**
     * Destructor.
     */
    ~Shaper();

    /**
     * @return samples of 48 kHz per symbol.
     */
    size_t samplesPerSymbol() const;

    /**
     * Take the next symbol; samplesPerSymbol() calls of output() follow.
     *
     * @param symbol: -3 to +3, or 0 after the end.
     */
    void input(const int8_t symbol);

    /**
     * @return the next sample, Hz.
     */
    float output();

private:
    static constexpr size_t SPS = 10; ///< Of the filter.

    InterpolatingFir<81, SPS> filter; ///< Transmit filter.
    float hzPerUnit;                  ///< Deviation of the symbol 1.
    float previous;                   ///< Last output of the filter.
    float value;                      ///< Output of the filter.
    size_t phase;                     ///< Next output of the filter.
    bool twice;                       ///< Raise its rate, at 4800 bit/s.
    bool between;                     ///< Next is between two outputs.
};

} // namespace NXDN

#endif // NXDN_SHAPER_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/FrameBits.hpp"
#include <algorithm>
#include <cstdlib>
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Decorrelator.hpp"
#include "protocols/M17/Interleaver.hpp"
#include "protocols/M17/Utils.hpp"

using namespace M17;

FrameBits::FrameBits(const frame_t &frame, const symbols_t *symbols,
                     const size_t first)
    : frame(frame), symbols(symbols), first(first)
{
}

FrameBits::~FrameBits()
{
}

uint16_t FrameBits::operator[](const size_t pos) const
{
    if ((first + pos) >= DATA_BITS)
        return UNKNOWN;

    const size_t place = interleavedPlace(first + pos, DATA_BITS);
    const bool flip = getBit(sequence, place);

    if (symbols == nullptr)
        return (getBit(frame, SYNC_BITS + place) != flip) ? 0xFFFF : 0;

    // First bit of a symbol: its sign. Second: an outer symbol, 3 not 1
    const int32_t level = (*symbols)[(SYNC_BITS + place) / 2];
    int32_t sure = ((place % 2) == 0) ? -level :
                                        (std::abs(level) - (2 * SYMBOL_UNIT));

    // Sure from one unit on: FM noise comes in clicks, which are not to
    // outweigh the bits around them
    sure = (sure * UNKNOWN) / SYMBOL_UNIT;
    sure = std::min(std::max(sure, -UNKNOWN), +UNKNOWN);

    return static_cast<uint16_t>(UNKNOWN + (flip ? -sure : sure));
}

constexpr int32_t FrameBits::UNKNOWN;

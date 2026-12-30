/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_FASTFORMAT_H
#define M17_FASTFORMAT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/m17_speed.h"
#include <cstddef>
#include <cstdint>

namespace M17
{

/**
 * How the 40 ms of a packet frame are used when it is not as the M17
 * specification has it, docs/specs/m17-fast.md. The sync word stays, what
 * follows has other symbols.
 */
struct FastFormat {
    static constexpr size_t MAX_SYMBOLS = 455;
    static constexpr size_t MAX_BITS = MAX_SYMBOLS * 3;
    static constexpr size_t MAX_DATA = 126;

    uint16_t symbolRate; ///< Symbols a second.
    uint16_t symbols;    ///< In a frame.
    uint8_t symbolBits;  ///< Bits of a symbol: 2 or 3.
    uint8_t data;        ///< Bytes of a packet in a frame.
    /// First symbol, in 48 kHz samples after the first of the sync word.
    uint8_t start;

    /**
     * @return 48 kHz samples from one symbol to the next.
     */
    size_t spacing() const
    {
        return 48000U / symbolRate;
    }

    /**
     * @param speed: how to send.
     * @return its format, nullptr for M17_SPEED_NORMAL and unknown ones.
     */
    static const FastFormat *get(const enum m17Speed speed);
};

} // namespace M17

#endif // M17_FASTFORMAT_H

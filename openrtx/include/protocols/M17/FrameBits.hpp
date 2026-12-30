/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_FRAME_BITS_H
#define M17_FRAME_BITS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>
#include "protocols/M17/Datatypes.hpp"

namespace M17
{

/**
 * The bits of a frame after its sync word, deinterleaved and decorrelated one
 * by one when read, as input of the soft decision Viterbi decoder. No copy of
 * them is made: it would take 736 bytes.
 */
class FrameBits
{
public:
    /**
     * Constructor.
     *
     * @param frame: the frame, with its sync word.
     * @param symbols: levels its symbols were received with, or nullptr to
     * take every bit of the frame as sure.
     * @param first: bit read as number zero.
     */
    FrameBits(const frame_t &frame, const symbols_t *symbols,
              const size_t first = 0);

    /**
     * Destructor.
     */
    ~FrameBits();

    /**
     * Get a bit.
     *
     * @param pos: its number. Bits after the end of the frame are unknown.
     * @return 0 for a sure zero to 0xFFFF for a sure one, 0x7FFF: unknown.
     */
    uint16_t operator[](const size_t pos) const;

private:
    static constexpr size_t SYNC_BITS = 16;  ///< Bits of the sync word.
    static constexpr size_t DATA_BITS = 368; ///< Bits after it.
    static constexpr int32_t UNKNOWN = 0x7FFF;

    const frame_t &frame;     ///< The frame.
    const symbols_t *symbols; ///< Levels of its symbols.
    size_t first;             ///< Bit read as number zero.
};

} // namespace M17

#endif // M17_FRAME_BITS_H

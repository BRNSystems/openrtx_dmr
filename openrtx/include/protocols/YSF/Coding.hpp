/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_CODING_H
#define YSF_CODING_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/YSF/Constants.hpp"
#include <cstddef>
#include <cstdint>

namespace YSF
{

/**
 * Steps shared by the frame encoder and decoder.
 */
class Coding
{
public:
    /**
     * XOR data with the whitening sequence, from its start.
     *
     * @param data: data, up to 20 bytes.
     * @param len: its length.
     */
    static void whiten(uint8_t *data, const size_t len);

    /**
     * CRC-16 of the FICH and data fields: CRC-CCITT, inverted.
     *
     * @param data: data.
     * @param len: its length.
     * @return the CRC, sent high byte first.
     */
    static uint16_t crc(const uint8_t *data, const size_t len);

    /**
     * Position of a dibit of a convolutionally encoded field, interleaved
     * over 20 rows: written row by row, read column by column.
     *
     * @param index: dibit index, in coding order.
     * @param columns: dibits of the field divided by 20.
     * @return bit position of the dibit in the interleaved field.
     */
    static size_t dibitPosition(const size_t index, const size_t columns);

    /**
     * Position of a bit of the voice channel, interleaved over 4 rows.
     *
     * @param index: bit index, 0 to 103.
     * @return bit position in the voice channel.
     */
    static size_t voicePosition(const size_t index);

    /**
     * Scrambling of the second AMBE+2 word, from the first: the DMR
     * pseudo-random sequence.
     *
     * @param first: 12 data bits of the first word.
     * @return the 23-bit sequence.
     */
    static uint32_t ambeScrambling(const uint16_t first);

    /**
     * Write an AMBE+2 frame into the voice channel of a payload block, as
     * V/D mode 2 carries it: the 49 vocoder bits, the first 27 sent three
     * times, whitened and interleaved.
     *
     * @param frame: frame being built.
     * @param block: payload block, 0 to BLOCKS - 1.
     * @param ambe: AMBE+2 frame in DMR air order, with its FEC.
     */
    static void encodeVoice(frame_t &frame, const size_t block,
                            const ambe_t &ambe);

    /**
     * Read the AMBE+2 frame of the voice channel of a payload block, voting
     * the bits sent three times.
     *
     * @param frame: received frame.
     * @param block: payload block, 0 to BLOCKS - 1.
     * @param ambe: filled with the frame in DMR air order, its FEC rebuilt.
     * @return the number of repeated bits that disagreed.
     */
    static uint8_t decodeVoice(const frame_t &frame, const size_t block,
                               ambe_t &ambe);
};

} // namespace YSF

#endif // YSF_CODING_H

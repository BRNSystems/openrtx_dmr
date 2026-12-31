/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_CODING_H
#define NXDN_CODING_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/Viterbi.hpp"
#include "protocols/NXDN/Constants.hpp"

namespace NXDN
{

/**
 * Channel coding of an NXDN frame: scrambler, CRC, convolutional code,
 * puncturing and interleaving of the SACCH and the FACCH1.
 */
class Coding
{
public:
    /**
     * Constructor.
     */
    Coding();

    /**
     * Destructor.
     */
    ~Coding();

    /**
     * Scramble or descramble all of a frame after its sync word.
     *
     * @param symbols: the frame, sent or received.
     */
    static void scramble(std::array<int8_t, FRAME_SYMBOLS> &symbols);

    /**
     * CRC of a message, most significant bit first, from all ones.
     *
     * @param data: bytes.
     * @param bits: number of bits, from the top bit of the first byte.
     * @param poly: polynomial without its highest term.
     * @param width: bits of the CRC.
     */
    static uint16_t crc(const uint8_t *data, const size_t bits,
                        const uint16_t poly, const size_t width);

    /**
     * Encode a SACCH.
     *
     * @param data: SR information and message part, 26 bits.
     * @param symbols: filled with its 30 symbols.
     */
    static void encodeSacch(const std::array<uint8_t, SACCH_BYTES> &data,
                            int8_t *symbols);

    /**
     * Encode a FACCH1.
     *
     * @param data: message.
     * @param symbols: filled with its 72 symbols.
     */
    static void encodeFacch(const facch_t &data, int8_t *symbols);

    /**
     * Decode a SACCH.
     *
     * @param symbols: its 30 symbols, descrambled.
     * @param data: filled with 26 bits and the CRC.
     * @return true if the CRC is right.
     */
    bool decodeSacch(const int8_t *symbols,
                     std::array<uint8_t, SACCH_BYTES> &data);

    /**
     * Decode a FACCH1.
     *
     * @param symbols: its 72 symbols, descrambled.
     * @param data: filled with the message.
     * @return true if the CRC is right.
     */
    bool decodeFacch(const int8_t *symbols, facch_t &data);

    /**
     * Voice frame out of received symbols.
     *
     * @param symbols: its 36 symbols, descrambled.
     * @param ambe: filled with the frame.
     */
    static void decodeVoice(const int8_t *symbols, ambe_t &ambe);

    /**
     * Symbols of a voice frame.
     *
     * @param ambe: the frame.
     * @param symbols: filled with 36 symbols.
     */
    static void encodeVoice(const ambe_t &ambe, int8_t *symbols);

private:
    static constexpr size_t SACCH_STEPS = 36;    ///< Bits coded, with tail.
    static constexpr size_t FACCH1_STEPS = 96;   ///< Bits coded, with tail.

    M17::BasicSoftViterbi<FACCH1_STEPS> viterbi; ///< Same code as M17.
};

} // namespace NXDN

#endif // NXDN_CODING_H

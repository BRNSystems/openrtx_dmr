/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/NXDN/Coding.hpp"
#include "protocols/M17/Utils.hpp"
#include <algorithm>
#include <cstring>

using namespace NXDN;

/*
 * Puncturing, tables of 4.5.2.1 and 4.5.2.2, as the coded bits come out.
 */
static constexpr std::array<uint8_t, 12> SACCH_PUNCTURE = {
    1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0,
};
static constexpr std::array<uint8_t, 4> FACCH1_PUNCTURE = { 1, 0, 1, 1 };

/*
 * Rows of the interleavers, written by rows and sent by columns.
 */
static constexpr size_t SACCH_ROWS = 5;
static constexpr size_t FACCH1_ROWS = 9;

static constexpr uint16_t CRC6_POLY = 0x27;
static constexpr uint16_t CRC12_POLY = 0x80F;
static constexpr size_t SACCH_INFO = 26;
static constexpr size_t FACCH1_INFO = 80;

/*
 * Scrambler register at the start of a frame, table 4.6-1, S8 first.
 */
static constexpr uint16_t SCRAMBLER_SEED = 0x0E4;

/*
 * Place of a bit sent in the punctured bits before the interleaver.
 */
static inline size_t deinterleave(const size_t sent, const size_t rows,
                                  const size_t columns)
{
    return ((sent % rows) * columns) + (sent / rows);
}

/*
 * Bit of two that a symbol stands for, table 3.3-1: sign, then size.
 */
static inline int8_t makeSymbol(const bool high, const bool low)
{
    const int8_t size = low ? 3 : 1;
    return high ? -size : size;
}

/*
 * Convolutional code, puncturing and interleaving of a field.
 */
template <size_t P>
static void encodeField(const uint8_t *data, const size_t steps,
                        const std::array<uint8_t, P> &puncture,
                        const size_t rows, const size_t sentBits,
                        int8_t *symbols)
{
    std::array<uint8_t, FACCH1_BITS / 8> punctured = {};
    uint8_t memory = 0;
    size_t used = 0;
    size_t place = 0;

    for (size_t i = 0; i < steps; i++) {
        const uint8_t bit = (data[i / 8] >> (7 - (i % 8))) & 1;
        memory = ((memory << 1) | bit) & 0x1F;
        // G1 = 1 + D3 + D4, G2 = 1 + D + D2 + D4
        const bool coded[2] = {
            (__builtin_popcount(memory & 0x19) & 1) != 0,
            (__builtin_popcount(memory & 0x17) & 1) != 0,
        };
        for (const bool out : coded) {
            if (puncture[place] != 0) {
                M17::setBit(punctured, used, out);
                used++;
            }
            place = (place + 1) % P;
        }
    }

    const size_t columns = sentBits / rows;
    for (size_t i = 0; i < sentBits; i += 2) {
        const size_t high = deinterleave(i, rows, columns);
        const size_t low = deinterleave(i + 1, rows, columns);
        symbols[i / 2] = makeSymbol(M17::getBit(punctured, high),
                                    M17::getBit(punctured, low));
    }
}

/*
 * How sure a bit is, 0 for a sure zero to 0xFFFF for a sure one.
 */
static inline uint16_t softBit(const int8_t symbol, const bool low)
{
    constexpr int32_t RANGE = 2 * SOFT_UNIT;
    const int32_t size = (symbol < 0) ? -symbol : symbol;
    const int32_t value = low ? (size - RANGE) : -symbol;
    const int32_t clipped = std::min(std::max(value, -RANGE), RANGE);

    return static_cast<uint16_t>(0x7FFF + ((clipped * 0x7FFF) / RANGE));
}

/*
 * Undo the interleaver of a field.
 */
static void softField(const int8_t *symbols, const size_t rows,
                      const size_t sentBits, uint16_t *bits)
{
    const size_t columns = sentBits / rows;

    for (size_t i = 0; i < sentBits; i++)
        bits[deinterleave(i, rows, columns)] = softBit(symbols[i / 2],
                                                       (i % 2) != 0);
}

Coding::Coding()
{
}

Coding::~Coding()
{
}

void Coding::scramble(std::array<int8_t, FRAME_SYMBOLS> &symbols)
{
    uint16_t reg = SCRAMBLER_SEED;

    for (size_t i = FSW_SYMBOLS; i < symbols.size(); i++) {
        if ((reg & 1) != 0)
            symbols[i] = -symbols[i];
        const uint16_t feedback = (reg ^ (reg >> 4)) & 1;
        reg = (reg >> 1) | (feedback << 8);
    }
}

uint16_t Coding::crc(const uint8_t *data, const size_t bits,
                     const uint16_t poly, const size_t width)
{
    const uint16_t top = 1 << (width - 1);
    const uint16_t mask = (top << 1) - 1;
    uint16_t reg = mask;

    for (size_t i = 0; i < bits; i++) {
        const bool bit = ((data[i / 8] >> (7 - (i % 8))) & 1) != 0;
        const bool feedback = ((reg & top) != 0) != bit;
        reg = (reg << 1) & mask;
        if (feedback)
            reg ^= poly;
    }

    return reg;
}

void Coding::encodeSacch(const std::array<uint8_t, SACCH_BYTES> &data,
                         int8_t *symbols)
{
    std::array<uint8_t, SACCH_BYTES + 1> coded = {};
    std::copy(data.begin(), data.end(), coded.begin());
    coded[3] &= 0xC0;
    coded[3] |= crc(coded.data(), SACCH_INFO, CRC6_POLY, 6);

    encodeField(coded.data(), SACCH_STEPS, SACCH_PUNCTURE, SACCH_ROWS,
                SACCH_BITS, symbols);
}

void Coding::encodeFacch(const facch_t &data, int8_t *symbols)
{
    std::array<uint8_t, FACCH1_BYTES + 2> coded = {};
    std::copy(data.begin(), data.end(), coded.begin());
    const uint16_t check = crc(data.data(), FACCH1_INFO, CRC12_POLY, 12);
    coded[10] = check >> 4;
    coded[11] = (check << 4) & 0xF0;

    encodeField(coded.data(), FACCH1_STEPS, FACCH1_PUNCTURE, FACCH1_ROWS,
                FACCH1_BITS, symbols);
}

bool Coding::decodeSacch(const int8_t *symbols,
                         std::array<uint8_t, SACCH_BYTES> &data)
{
    std::array<uint16_t, SACCH_BITS> bits;
    softField(symbols, SACCH_ROWS, SACCH_BITS, bits.data());
    viterbi.decodeRun(bits, SACCH_STEPS, data.data(), data.size(),
                      SACCH_PUNCTURE);

    return crc(data.data(), SACCH_INFO, CRC6_POLY, 6) == (data[3] & 0x3F);
}

bool Coding::decodeFacch(const int8_t *symbols, facch_t &data)
{
    std::array<uint16_t, FACCH1_BITS> bits;
    softField(symbols, FACCH1_ROWS, FACCH1_BITS, bits.data());

    // Four bits before the 92 of the message and its CRC
    std::array<uint8_t, (FACCH1_STEPS) / 8> out;
    viterbi.decodeRun(bits, FACCH1_STEPS, out.data(), out.size(),
                      FACCH1_PUNCTURE);
    for (size_t i = 0; i < data.size(); i++)
        data[i] = (out[i] << 4) | (out[i + 1] >> 4);
    const uint16_t check = ((out[10] & 0x0F) << 8) | out[11];

    return crc(data.data(), FACCH1_INFO, CRC12_POLY, 12) == check;
}

void Coding::decodeVoice(const int8_t *symbols, ambe_t &ambe)
{
    for (size_t i = 0; i < (8 * AMBE_BYTES); i++)
        M17::setBit(ambe, i, softBit(symbols[i / 2], (i % 2) != 0) > 0x7FFF);
}

void Coding::encodeVoice(const ambe_t &ambe, int8_t *symbols)
{
    for (size_t i = 0; i < (4 * AMBE_BYTES); i++)
        symbols[i] = makeSymbol(M17::getBit(ambe, 2 * i),
                                M17::getBit(ambe, (2 * i) + 1));
}

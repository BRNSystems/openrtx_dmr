/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Whitening sequence, CRC and interleaving of MMDVMHost
 * (https://github.com/g4klx/MMDVMHost, YSFPayload.cpp, YSFFICH.cpp, CRC.cpp).
 * The scrambling of the AMBE+2 second word is the generator of mbelib
 * (mbe_demodulateAmbe3600x2450Data), checked against all 4096 entries of the
 * PRNG_TABLE of MMDVM_CM (https://github.com/nostar/MMDVM_CM,
 * YSF2DMR/ModeConv.cpp).
 *
 * The voice channel holds the 49 bits of an AMBE+2 frame as MMDVM_CM converts
 * between DMR and YSF (ModeConv.cpp, putAMBE2YSF() and putYSF()): the 12
 * data bits of the Golay(24,12) word A and of the descrambled Golay(23,12)
 * word B, then the 25 bits of C. A, B and C sit in the DMR frame at the
 * positions of its DMR_A_TABLE, DMR_B_TABLE and DMR_C_TABLE.
 */

#include "protocols/YSF/Coding.hpp"
#include "protocols/M17/Golay.hpp"
#include "protocols/M17/Utils.hpp"
#include "core/crc.h"

using namespace YSF;

static constexpr uint8_t WHITENING[] = {
    0x93, 0xD7, 0x51, 0x21, 0x9C, 0x2F, 0x6C, 0xD0, 0xEF, 0x0F,
    0xF8, 0x3D, 0xF1, 0x73, 0x20, 0x94, 0xED, 0x1E, 0x7C, 0xD8,
};

static constexpr size_t INTERLEAVE_ROWS = 20;
static constexpr size_t VOICE_ROWS = 4;
static constexpr size_t VOICE_COLUMNS = 26;
static constexpr size_t SCRAMBLING_BITS = 23;

static constexpr size_t VOICE_BITS = 104;
static constexpr size_t VOICE_BYTES = VOICE_BITS / 8;
static constexpr size_t VOICE_OFFSET = 40; ///< After the data channel.
static constexpr size_t TRIPLETS = 27;     ///< Bits sent three times.
static constexpr size_t SINGLES = 22;      ///< Bits sent once.
static constexpr size_t WORD_BITS = 12;    ///< Data bits of A and B.

/* Positions of the bits of A, B and C in a DMR AMBE+2 frame, MSB first */
static constexpr uint8_t A_POS[] = {
    0,  4,  8,  12, 16, 20, 24, 28, 32, 36, 40, 44,
    48, 52, 56, 60, 64, 68, 1,  5,  9,  13, 17, 21,
};
static constexpr uint8_t B_POS[] = {
    25, 29, 33, 37, 41, 45, 49, 53, 57, 61, 65, 69,
    2,  6,  10, 14, 18, 22, 26, 30, 34, 38, 42,
};
static constexpr uint8_t C_POS[] = {
    46, 50, 54, 58, 62, 66, 70, 3,  7,  11, 15, 19, 23,
    27, 31, 35, 39, 43, 47, 51, 55, 59, 63, 67, 71,
};

using voice_t = std::array<uint8_t, VOICE_BYTES>;

/*
 * Bits of a DMR frame at the given positions, the first the most significant.
 */
template <size_t N>
static uint32_t readWord(const ambe_t &ambe, const uint8_t (&pos)[N])
{
    uint32_t word = 0;

    for (size_t i = 0; i < N; i++)
        word = (word << 1) | (M17::getBit(ambe, pos[i]) ? 1 : 0);

    return word;
}

template <size_t N>
static void writeWord(ambe_t &ambe, const uint8_t (&pos)[N],
                      const uint32_t word)
{
    for (size_t i = 0; i < N; i++)
        M17::setBit(ambe, pos[i], (word >> (N - 1 - i)) & 1);
}

/*
 * Bit offset of the voice channel of a payload block in a frame.
 */
static size_t voiceOffset(const size_t block)
{
    return ((PAYLOAD_OFFSET + (block * BLOCK_BYTES)) * 8) + VOICE_OFFSET;
}

void Coding::whiten(uint8_t *data, const size_t len)
{
    for (size_t i = 0; (i < len) && (i < sizeof(WHITENING)); i++)
        data[i] ^= WHITENING[i];
}

uint16_t Coding::crc(const uint8_t *data, const size_t len)
{
    return ~crc_ccitt(data, len);
}

size_t Coding::dibitPosition(const size_t index, const size_t columns)
{
    size_t row = index / columns;
    size_t column = index % columns;

    return (2 * row) + (2 * INTERLEAVE_ROWS * column);
}

size_t Coding::voicePosition(const size_t index)
{
    size_t row = index / VOICE_COLUMNS;
    size_t column = index % VOICE_COLUMNS;

    return row + (VOICE_ROWS * column);
}

uint32_t Coding::ambeScrambling(const uint16_t first)
{
    uint32_t pr = 16 * first;
    uint32_t sequence = 0;

    for (size_t i = 0; i < SCRAMBLING_BITS; i++) {
        pr = ((173 * pr) + 13849) & 0xFFFF;
        sequence = (sequence << 1) | (pr >> 15);
    }

    return sequence;
}

void Coding::encodeVoice(frame_t &frame, const size_t block, const ambe_t &ambe)
{
    uint32_t a = readWord(ambe, A_POS) >> WORD_BITS;
    uint32_t b = readWord(ambe, B_POS) ^ ambeScrambling(a);
    uint32_t c = readWord(ambe, C_POS);
    // 27 bits sent three times, then 22 once, then a zero pad bit
    uint32_t tripled = (a << 15) | ((b >> 11) << 3) | (c >> 22);
    voice_t vch = {};

    for (size_t i = 0; i < TRIPLETS; i++) {
        bool bit = (tripled >> (TRIPLETS - 1 - i)) & 1;
        for (size_t j = 0; j < 3; j++)
            M17::setBit(vch, (3 * i) + j, bit);
    }

    for (size_t i = 0; i < SINGLES; i++)
        M17::setBit(vch, (3 * TRIPLETS) + i, (c >> (SINGLES - 1 - i)) & 1);

    whiten(vch.data(), vch.size());

    size_t offset = voiceOffset(block);
    for (size_t i = 0; i < VOICE_BITS; i++)
        M17::setBit(frame, offset + voicePosition(i), M17::getBit(vch, i));
}

uint8_t Coding::decodeVoice(const frame_t &frame, const size_t block,
                            ambe_t &ambe)
{
    size_t offset = voiceOffset(block);
    voice_t vch;
    uint8_t errors = 0;

    for (size_t i = 0; i < VOICE_BITS; i++)
        M17::setBit(vch, i, M17::getBit(frame, offset + voicePosition(i)));

    whiten(vch.data(), vch.size());

    uint32_t tripled = 0;
    for (size_t i = 0; i < TRIPLETS; i++) {
        uint8_t votes = 0;
        for (size_t j = 0; j < 3; j++)
            votes += M17::getBit(vch, (3 * i) + j) ? 1 : 0;

        if ((votes == 1) || (votes == 2))
            errors++;
        tripled = (tripled << 1) | ((votes >= 2) ? 1 : 0);
    }

    uint32_t singles = 0;
    for (size_t i = 0; i < SINGLES; i++)
        singles = (singles << 1)
                | (M17::getBit(vch, (3 * TRIPLETS) + i) ? 1 : 0);

    uint16_t a = tripled >> 15;
    uint16_t b = (tripled >> 3) & 0x0FFF;
    uint32_t c = ((tripled & 0x07) << SINGLES) | singles;

    // The DMR frame, its Golay words and scrambling rebuilt
    writeWord(ambe, A_POS, M17::golay24_encode(a));
    writeWord(ambe, B_POS, (M17::golay24_encode(b) >> 1) ^ ambeScrambling(a));
    writeWord(ambe, C_POS, c);

    return errors;
}

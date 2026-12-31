/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/data/ax25.h"

using namespace DSTAR;

/*
 * Header bits and two zeros to end the convolutional code.
 */
static constexpr size_t INFO_BITS = 8 * HEADER_BYTES;
static constexpr size_t STEPS = INFO_BITS + 2;
static constexpr size_t STATES = 4;

/*
 * Interleaver, AP3 of STD7.0: written by columns of 24, sent by rows. The
 * last column has 12 bits.
 */
static constexpr size_t ROWS = 24;
static constexpr size_t LONG_ROWS = 12;
static constexpr size_t SHORT_COLUMNS = 27;

/*
 * Scrambler, Ap1.1: x7 + x4 + 1, all ones at the start.
 */
class Scrambler
{
public:
    bool next()
    {
        const uint8_t out = ((state >> 3) ^ (state >> 6)) & 1;
        state = ((state << 1) | out) & 0x7F;
        return out != 0;
    }

private:
    uint8_t state = 0x7F;
};

/*
 * Place on the air of a coded bit.
 */
static inline size_t interleave(const size_t coded)
{
    const size_t row = coded % ROWS;
    const size_t extra = (row < LONG_ROWS) ? row : LONG_ROWS;

    return (row * SHORT_COLUMNS) + extra + (coded / ROWS);
}

/*
 * Coded bits of a bit after two others: G1 = 1 + D + D2, G2 = 1 + D2. The
 * state has the last bit in bit 0, the one before in bit 1.
 */
static inline bool firstBit(const uint8_t bit, const uint8_t state)
{
    return ((bit ^ state ^ (state >> 1)) & 1) != 0;
}

static inline bool secondBit(const uint8_t bit, const uint8_t state)
{
    return ((bit ^ (state >> 1)) & 1) != 0;
}

Coding::Coding()
{
}

Coding::~Coding()
{
}

uint16_t Coding::check(const uint8_t *data, const size_t length)
{
    return ax25_fcs(data, length);
}

void Coding::encodeHeader(const header_t &header, headerBits_t &sent)
{
    uint8_t state = 0;

    sent.fill(0);
    for (size_t i = 0; i < STEPS; i++) {
        const uint8_t bit = (i < INFO_BITS) ? ((header[i / 8] >> (i % 8)) & 1) :
                                              0;
        const bool coded[2] = { firstBit(bit, state), secondBit(bit, state) };
        for (size_t k = 0; k < 2; k++) {
            const size_t place = interleave((2 * i) + k);
            sent[place / 8] |= (coded[k] ? 1 : 0) << (place % 8);
        }
        state = ((state << 1) | bit) & (STATES - 1);
    }

    Scrambler scrambler;
    for (size_t i = 0; i < HEADER_BITS; i++)
        sent[i / 8] ^= (scrambler.next() ? 1 : 0) << (i % 8);
}

bool Coding::decodeHeader(softHeader_t &soft, header_t &header)
{
    // For each state after a step, the older bit of the one before: 4 bits
    std::array<uint8_t, STEPS / 2> decisions;
    std::array<int32_t, STATES> metric = { 0, INT16_MIN, INT16_MIN, INT16_MIN };
    Scrambler scrambler;

    for (int8_t &bit : soft) {
        if (scrambler.next())
            bit = -bit;
    }

    decisions.fill(0);
    for (size_t i = 0; i < STEPS; i++) {
        const int32_t first = soft[interleave(2 * i)];
        const int32_t second = soft[interleave((2 * i) + 1)];
        const std::array<int32_t, STATES> old = metric;

        for (uint8_t state = 0; state < STATES; state++) {
            const uint8_t bit = state & 1;
            int32_t path[2];
            for (uint8_t older = 0; older < 2; older++) {
                const uint8_t from = (state >> 1) | (older << 1);
                path[older] = old[from] + (firstBit(bit, from) ? first : -first)
                            + (secondBit(bit, from) ? second : -second);
            }
            const uint8_t better = (path[1] > path[0]) ? 1 : 0;
            metric[state] = path[better];
            decisions[i / 2] |= better << (state + ((i % 2) * STATES));
        }
    }

    header.fill(0);
    uint8_t state = 0;
    for (size_t i = STEPS; i-- > 0;) {
        if (i < INFO_BITS)
            header[i / 8] |= (state & 1) << (i % 8);
        const uint8_t older = (decisions[i / 2] >> (state + ((i % 2) * STATES)))
                            & 1;
        state = (state >> 1) | (older << 1);
    }

    const uint16_t sum = header[HEADER_BYTES - 2]
                       | (header[HEADER_BYTES - 1] << 8);
    return check(header.data(), HEADER_BYTES - 2) == sum;
}

void Coding::scramble(data_t &data)
{
    Scrambler scrambler;

    for (size_t i = 0; i < (8 * DATA_BYTES); i++)
        data[i / 8] ^= (scrambler.next() ? 1 : 0) << (i % 8);
}

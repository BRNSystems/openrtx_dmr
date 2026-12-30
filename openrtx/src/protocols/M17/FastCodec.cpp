/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/FastCodec.hpp"
#include "protocols/M17/Decorrelator.hpp"
#include <algorithm>
#include <cstring>

using namespace M17;

/*
 * Rate 3/4 out of the rate 1/2 code of M17: two of six bits left out.
 */
static constexpr std::array<uint8_t, 6> FAST_PUNCTURE = { 1, 1, 0, 1, 1, 0 };

/*
 * Levels by the bits of a symbol. Neighbours differ in one bit; with two bits
 * the levels are those of M17.
 */
static constexpr int8_t LEVELS_4[] = { +1, +3, -1, -3 };
static constexpr int8_t LEVELS_8[] = { +1, +3, +7, +5, -1, -3, -7, -5 };

static constexpr size_t SPREAD = 211; ///< A prime no number of bits holds.
static constexpr uint8_t EOF_BIT = 0x80;
static constexpr uint8_t COUNTER_MASK = 0x7F;
static constexpr size_t TAIL_BITS = 4;

static_assert(FastFormat::MAX_DATA <= PacketChunk::MAX_DATA,
              "A frame of every format must fit");

/*
 * Place in the frame of a coded bit, so that a burst of noise spreads.
 */
static size_t place(const size_t bit, const size_t bits)
{
    return (bit * SPREAD) % bits;
}

static bool whitening(const size_t bit)
{
    return (sequence[(bit / 8) % sequence.size()] >> (7 - (bit % 8))) & 1;
}

FastCodec::FastCodec()
{
    bytes.fill(0);
    soft.fill(0);
}

FastCodec::~FastCodec()
{
}

void FastCodec::encode(const FastFormat &format, const PacketChunk &chunk,
                       int8_t *symbols)
{
    const size_t bits = format.symbols * format.symbolBits;
    const int8_t *levels = (format.symbolBits == 3) ? LEVELS_8 : LEVELS_4;

    bytes.fill(0);
    memcpy(bytes.data(), chunk.data.data(), format.data);
    bytes[format.data] = (chunk.last ? EOF_BIT : 0)
                       | (chunk.counter & COUNTER_MASK);

    // The bits of the symbols first, then their levels in place
    memset(symbols, 0, format.symbols);
    encoder.reset();

    size_t coded = 0; // Bits out of the coder
    size_t used = 0;  // Those not left out
    for (size_t i = 0; used < bits; i++) {
        uint8_t pair[2] = { 0, 0 };
        const uint8_t byte = (i < bytes.size()) ? bytes[i] : 0;
        encoder.encode(&byte, pair, 1);

        for (size_t b = 0; (b < 16) && (used < bits); b++, coded++) {
            if (FAST_PUNCTURE[coded % FAST_PUNCTURE.size()] == 0)
                continue;

            const size_t to = place(used, bits);
            const bool bit = ((pair[b / 8] >> (7 - (b % 8))) & 1)
                          != whitening(to);
            const size_t shift = format.symbolBits - 1
                               - (to % format.symbolBits);
            symbols[to / format.symbolBits] |= bit << shift;
            used++;
        }
    }

    for (size_t i = 0; i < format.symbols; i++)
        symbols[i] = levels[symbols[i]];
}

void FastCodec::demap(const FastFormat &format, const float *symbols)
{
    static constexpr float CERTAIN = 8.0f; ///< Squared distance of a sure bit.
    static constexpr float HALF = 32767.0f;

    const size_t bits = format.symbols * format.symbolBits;
    const size_t levelCount = 1U << format.symbolBits;
    const int8_t *levels = (format.symbolBits == 3) ? LEVELS_8 : LEVELS_4;

    for (size_t i = 0; i < bits; i++) {
        const size_t from = place(i, bits);
        const float value = symbols[from / format.symbolBits];
        const size_t shift = format.symbolBits - 1 - (from % format.symbolBits);

        // Distance to the nearest level with this bit 0, and with 1
        float nearest[2] = { 1e9f, 1e9f };
        for (size_t s = 0; s < levelCount; s++) {
            const float diff = value - levels[s];
            float &best = nearest[(s >> shift) & 1];
            best = std::min(best, diff * diff);
        }

        float sure = (nearest[0] - nearest[1]) / CERTAIN;
        sure = std::min(std::max(sure, -1.0f), 1.0f);
        if (whitening(from))
            sure = -sure;
        soft[i] = static_cast<uint16_t>(HALF + (sure * HALF));
    }
}

uint32_t FastCodec::decode(const FastFormat &format, const float *symbols,
                           PacketChunk &chunk)
{
    demap(format, symbols);

    const size_t size = format.data + 1;
    const uint32_t corrected = viterbi.decodeRun(
        soft.data(), (size * 8) + TAIL_BITS, bytes.data(), size, FAST_PUNCTURE);

    memcpy(chunk.data.data(), bytes.data(), format.data);
    chunk.last = (bytes[format.data] & EOF_BIT) != 0;
    chunk.counter = bytes[format.data] & COUNTER_MASK;

    return ((corrected / 0xFF) * 1000)
         / (format.symbols * format.symbolBits * 0x101);
}

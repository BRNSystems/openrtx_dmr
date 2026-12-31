/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/FlexReceiver.hpp"

#include <algorithm>
#include <cstdlib>

constexpr int32_t FlexReceiver::LEVEL_MIN;

// MC68175 Technical Data Sheet, revision 1, page A-3 to A-5 for the rates;
// docs/specs/flex.md for the source of the codes
const std::array<FlexReceiver::Mode, FlexReceiver::MODES> FlexReceiver::TABLE = {
    {
        { 0x870C, false, false },
        { 0xB068, false, true },
        { 0x7B18, true, false },
        { 0xDEA0, true, true },
    }
};

FlexReceiver::FlexReceiver()
{
    reset();
}

FlexReceiver::~FlexReceiver()
{
}

void FlexReceiver::reset()
{
    registers.fill(0);
    line.fill(0);
    cursors.fill({ 0, 0 });
    for (auto &frame : frames)
        for (auto &words : frame)
            words.fill(0);
    meanSum = 0;
    centre = 0;
    level = 0;
    before = 0;
    lastSymbol = 0;
    between = 0;
    wait = 0;
    highSum = 0;
    lowSum = 0;
    info = 0;
    column = 0;
    meanPos = 0;
    highs = 0;
    lows = 0;
    run = 0;
    mode = 0;
    receiving = 0;
    reading = PHASES;
    state = HUNT;
    inverted = false;
    half = false;
    odd = false;
}

void FlexReceiver::update(const int16_t *samples, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        sample(samples[i]);
}

bool FlexReceiver::nextPage(struct flexPage *page)
{
    const Words &words = frames[1U - receiving];

    while (reading < PHASES) {
        if (flex_nextPage(words[reading].data(), &cursors[reading], page))
            return true;
        reading++;
    }

    return false;
}

void FlexReceiver::sample(const int16_t in)
{
    meanSum += in - line[meanPos];
    line[meanPos] = in;

    // The same scale with half the length, for the shorter symbols
    const bool fast = (state >= SYNC2) && TABLE[mode].fast;
    const size_t length = fast ? (BOX / 2U) : BOX;
    int32_t value = 0;
    size_t pos = meanPos;
    for (size_t i = 0; i < length; i++) {
        value += line[pos];
        pos = (pos > 0U) ? (pos - 1U) : (MEAN - 1U);
    }
    if (fast)
        value *= 2;

    if (state == HUNT)
        hunt(value);
    else
        track(value);

    before = value;
    meanPos = (meanPos + 1U) % MEAN;
}

void FlexReceiver::hunt(const int32_t value)
{
    const int32_t mean = meanSum / static_cast<int32_t>(MEAN / BOX);
    uint64_t &bits = registers[meanPos % SYMBOL];
    bool fits = false;

    // A 1 is the lower frequency here
    bits = (bits << 1) | ((value < mean) ? 1U : 0U);

    const uint32_t middle = static_cast<uint32_t>(bits >> 16);
    const int markerErrors = __builtin_popcountl(middle ^ MARKER);
    if ((markerErrors <= SYNC_ERRORS) || (markerErrors >= 32 - SYNC_ERRORS)) {
        const bool upside = markerErrors > SYNC_ERRORS;
        const uint64_t right = upside ? ~bits : bits;
        for (size_t i = 0; i < MODES; i++) {
            const uint64_t code = TABLE[i].code;
            const uint64_t want = (code << 48)
                                | (static_cast<uint64_t>(MARKER) << 16)
                                | (code ^ 0xFFFFU);
            if (__builtin_popcountll(right ^ want) <= SYNC_ERRORS) {
                fits = true;
                mode = i;
                inverted = upside;
            }
        }
    }

    if (fits)
        run++;
    if ((run == 0U) || (fits && (run < SYMBOL)))
        return;

    // The middle of the samples that fit is that of the symbol
    const int32_t late = ((run + (fits ? -1 : 1)) * ONE) / 2;
    run = 0;
    centre = mean;
    level = 1; // Not known yet: every change moves the clock
    lastSymbol = value;
    wait = HALF_SLOW - late;
    half = true;
    if (wait <= 0) {
        wait += HALF_SLOW;
        between = value;
        half = false;
    }
    highSum = 0;
    lowSum = 0;
    highs = 0;
    lows = 0;
    info = 0;
    column = 0;
    state = HEADER;
}

void FlexReceiver::track(const int32_t value)
{
    wait -= ONE;
    if (wait > 0)
        return;

    // The time was up between the last sample and this one
    const int32_t at = value + (((value - before) * wait) / ONE);
    const bool fast = (state >= SYNC2) && TABLE[mode].fast;
    wait += fast ? HALF_FAST : HALF_SLOW;
    half = !half;
    if (!half) {
        between = at;
        return;
    }

    // Half way in time is half way in level, or the clock is off
    const int32_t change = at - lastSymbol;
    if (std::abs(change) > level) {
        const int32_t error = between - ((at + lastSymbol) / 2);
        const int32_t step = (state == HEADER) ? FIRST_STEP : TIME_STEP;
        if (error != 0)
            wait += ((error > 0) == (change > 0)) ? -step : step;
    }
    lastSymbol = at;
    symbol(at);
}

void FlexReceiver::symbol(const int32_t value)
{
    switch (state) {
        case HEADER:
            headerSymbol(value);
            break;

        case SYNC2:
            column++;
            if (column >= (TABLE[mode].fast ? (2U * SYNC2_SLOW) : SYNC2_SLOW)) {
                column = 0;
                odd = false;
                state = DATA;
            }
            break;

        case DATA:
            dataSymbol(value);
            break;

        default:
            break;
    }
}

void FlexReceiver::headerSymbol(const int32_t value)
{
    const bool high = value > centre;

    // Only the outer levels are used here
    if (high) {
        highSum += value - centre;
        highs++;
    } else {
        lowSum += value - centre;
        lows++;
    }

    // From now on the first bit is the lowest and a 1 is high
    if (column >= TAIL)
        info |= (high ? 1UL : 0UL) << (column - TAIL);
    column++;
    if (column < HEADER_BITS)
        return;

    column = 0;
    state = startData() ? SYNC2 : HUNT;
}

bool FlexReceiver::startData()
{
    if ((highs == 0U) || (lows == 0U))
        return false;

    const int32_t high = highSum / highs;
    const int32_t low = lowSum / lows;
    centre += (high + low) / 2;
    level = (high - low) / 2;
    if (level < LEVEL_MIN)
        return false;

    // The sum shows a word upside down, whichever way the code was
    if (inverted)
        info = ~info;
    uint32_t other = ~info;
    flex_correct(&info);
    flex_correct(&other);
    if (!flex_sumRight(info)) {
        inverted = !inverted;
        if (!flex_sumRight(other))
            return false;
    }

    // The next time is at the edge of the first short symbol as well; the
    // shorter filter is earlier, by a quarter of the long one
    if (TABLE[mode].fast)
        wait -= static_cast<int32_t>(BOX / 4U) * ONE;

    for (auto &words : frames[receiving])
        words.fill(0);
    return true;
}

void FlexReceiver::dataSymbol(const int32_t value)
{
    const int32_t from = value - centre;
    const bool high = from >= 0;
    const bool inner = TABLE[mode].fourLevels
                    && (std::abs(from) < ((level * 2) / 3));

    // The levels follow the signal, not what is far off, as noise
    const int32_t amount = inner ? (level / 3) : level;
    const int32_t error = from - (high ? amount : -amount);
    if (std::abs(error) < (level / 4)) {
        centre += error / (1 << LEVEL_SHIFT);
        if (!inner)
            level += (high ? error : -error) / (1 << LEVEL_SHIFT);
    }
    level = std::max(level, LEVEL_MIN);

    Words &words = frames[receiving];
    const size_t word = ((column / BLOCK_BITS) * FLEX_BLOCK_WORDS)
                      + (column % FLEX_BLOCK_WORDS);
    const size_t bit = (column % BLOCK_BITS) / FLEX_BLOCK_WORDS;
    const size_t phase = odd ? 2U : 0U;

    if (high != inverted)
        words[phase][word] |= 1UL << bit;
    if (inner)
        words[phase + 1U][word] |= 1UL << bit;

    if (TABLE[mode].fast) {
        odd = !odd;
        if (odd)
            return;
    }

    column++;
    if ((column % BLOCK_BITS) != 0U)
        return;
    if (!endBlock() || (column >= (FLEX_BLOCKS * BLOCK_BITS)))
        endFrame();
}

bool FlexReceiver::endBlock()
{
    const size_t end = (column / BLOCK_BITS) * FLEX_BLOCK_WORDS;
    bool clean = false;

    for (size_t phase = 0; phase < PHASES; phase++) {
        const bool used = ((phase < 2U) || TABLE[mode].fast)
                       && (((phase % 2U) == 0U) || TABLE[mode].fourLevels);
        for (size_t i = end - FLEX_BLOCK_WORDS; used && (i < end); i++) {
            // Noise gives words that can be corrected, but none without need
            if (flex_correct(&frames[receiving][phase][i]) == 0)
                clean = true;
        }
    }

    return clean;
}

void FlexReceiver::endFrame()
{
    // What was not received is not taken for fill
    for (auto &words : frames[receiving])
        for (size_t i = (column / BLOCK_BITS) * FLEX_BLOCK_WORDS;
             i < FLEX_WORDS; i++)
            words[i] = FLEX_WORD_BAD;

    receiving = 1U - receiving;
    reading = 0;
    cursors.fill({ 0, 0 });
    registers.fill(0);
    state = HUNT;
}

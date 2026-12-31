/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/NXDN/Demodulator.hpp"
#include <algorithm>

using namespace NXDN;

/*
 * Receive filter at 5 samples per symbol, 3.5 of TS 1-A: root raised cosine
 * of roll-off 0.2 divided by a sinc, 8 symbols long, unity gain at DC.
 */
static constexpr std::array<float, 41> RX_TAPS = {
    0.01115899f,  0.00551654f,  -0.00468026f, -0.01513413f, -0.02040155f,
    -0.01643554f, -0.00293830f, 0.01566804f,  0.03137346f,  0.03565435f,
    0.02339954f,  -0.00395566f, -0.03761136f, -0.06361128f, -0.06757061f,
    -0.04029084f, 0.01791101f,  0.09600860f,  0.17494851f,  0.23346779f,
    0.25504536f,  0.23346779f,  0.17494851f,  0.09600860f,  0.01791101f,
    -0.04029084f, -0.06757061f, -0.06361128f, -0.03761136f, -0.00395566f,
    0.02339954f,  0.03565435f,  0.03137346f,  0.01566804f,  -0.00293830f,
    -0.01643554f, -0.02040155f, -0.01513413f, -0.00468026f, 0.00551654f,
    0.01115899f,
};

/*
 * Frame sync word, table 4.4-2.
 */
static constexpr std::array<int8_t, FSW_SYMBOLS> FSW = {
    -3, 1, -3, 3, -3, -3, 3, 3, -1, 3,
};

Demodulator::Demodulator(const Rate rate)
    : filter(RX_TAPS), clock(SPS), halve(rate == Rate::BPS_4800)
{
    reset();
}

Demodulator::~Demodulator()
{
}

void Demodulator::reset()
{
    symbols.fill(0);
    filter.reset();
    sync.reset();
    level = { 0.0f, 1.0f, 0.0f };
    held = 0.0f;
    index = SEARCHING;
    missed = 0;
    confirmed = false;
    window = false;
    second = false;
}

bool Demodulator::sample(const int16_t raw)
{
    float input = raw;
    if (halve) {
        // 12 kHz are enough for 2400 symbols/s, and the same filter fits
        second = !second;
        if (second) {
            held = input;
            return false;
        }
        input = 0.5f * (held + input);
    }

    const float value = filter(input);

    if (index == SEARCHING) {
        if (sync.update(value, FSW, THRESHOLD))
            lock(value);
        return false;
    }

    float symbol;
    bool ready = false;
    if (clock.update(value, symbol)) {
        const float soft = (symbol - level.offset) * SOFT_UNIT / level.gain;
        symbols[index] =
            static_cast<int8_t>(std::min(std::max(soft, -127.0f), 127.0f));
        index++;
        if (index == FRAME_SYMBOLS) {
            ready = true;
            index = 0;
        } else if (index == (FSW_SYMBOLS - 1)) {
            window = true;
            sync.clearPeak();
        }
    }

    checkSync(value);
    return ready;
}

softFrame_t &Demodulator::frame()
{
    return symbols;
}

bool Demodulator::isLocked() const
{
    return confirmed;
}

bool Demodulator::isReceiving() const
{
    return index != SEARCHING;
}

void Demodulator::lock(const float newest)
{
    level = sync.peak();
    clock.start(sync.elapsed(), newest);
    index = FSW_SYMBOLS;
    missed = 0;
    confirmed = false;
    window = false;
}

void Demodulator::checkSync(const float value)
{
    if ((window == false) && confirmed) {
        sync.push(value);
        return;
    }

    const bool found = sync.update(value, FSW, THRESHOLD);

    if (window == false) {
        // One sync word may be chance: a better one takes its place
        if (found && (sync.peak().quality > level.quality))
            lock(value);
        return;
    }

    if (found) {
        // The clock may still stand before the last symbol of the word
        const float late = (index == FSW_SYMBOLS) ? 0.0f : SPS;
        const float error = clock.elapsed() - late - sync.elapsed();
        clock.adjust(0.5f * error);
        level = sync.peak();
        missed = 0;
        confirmed = true;
        window = false;
        return;
    }

    if ((index < FSW_SYMBOLS) || (clock.elapsed() < (0.5f * SPS)))
        return;

    // Past its place
    window = false;
    missed++;
    if ((confirmed == false) || (missed >= MAX_MISSED)) {
        index = SEARCHING;
        confirmed = false;
        sync.clearPeak();
    }
}

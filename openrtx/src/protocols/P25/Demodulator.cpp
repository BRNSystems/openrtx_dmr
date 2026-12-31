/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/P25/Demodulator.hpp"
#include <algorithm>

using namespace P25;

/*
 * Receive filter at 5 samples per symbol: the average over a symbol, which the
 * transmit filter makes up for (docs/specs/p25.md), up to the 2880 Hz of the
 * signal, and nothing above. Unity gain at DC.
 */
static constexpr std::array<float, 31> RX_TAPS = {
    0.00082137f,  -0.00000143f, -0.00166916f, -0.00273817f, -0.00130940f,
    0.00283249f,  0.00663789f,  0.00514555f,  -0.00384456f, -0.01487902f,
    -0.01466218f, 0.01093760f,  0.06595527f,  0.13730248f,  0.19830180f,
    0.22233893f,  0.19830180f,  0.13730248f,  0.06595527f,  0.01093760f,
    -0.01466218f, -0.01487902f, -0.00384456f, 0.00514555f,  0.00663789f,
    0.00283249f,  -0.00130940f, -0.00273817f, -0.00166916f, -0.00000143f,
    0.00082137f,
};

/*
 * Frame sync 5575F5FF77FF, docs/specs/p25.md.
 */
static constexpr std::array<int8_t, SYNC_SYMBOLS> FRAME_SYNC = {
    3,  3,  3,  3,  3, -3, 3, 3,  -3, -3, 3,  3,
    -3, -3, -3, -3, 3, -3, 3, -3, -3, -3, -3, -3,
};

Demodulator::Demodulator() : filter(RX_TAPS), clock(SPS)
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
    silence = 0;
    index = SEARCHING;
    locked = false;
}

Demodulator::Event Demodulator::sample(const int16_t raw)
{
    const float value = filter(raw);
    float symbol;

    if (locked && (silence++ > LOST_AFTER)) {
        locked = false;
        return Event::LOST;
    }

    if (index == SEARCHING) {
        if (sync.update(value, FRAME_SYNC, THRESHOLD)) {
            level = sync.peak();
            clock.start(sync.elapsed(), value);
            index = SYNC_SYMBOLS;
        }
        return Event::NONE;
    }

    // For the frame sync of the next unit
    sync.push(value);
    if ((clock.update(value, symbol) == false) || (takeSymbol(symbol) == false))
        return Event::NONE;

    silence = 0;
    locked = true;
    return Event::UNIT;
}

const Nid &Demodulator::nid() const
{
    return identifier;
}

const softUnit_t &Demodulator::unit() const
{
    return symbols;
}

bool Demodulator::isLocked() const
{
    return locked;
}

bool Demodulator::takeSymbol(const float symbol)
{
    const size_t at = index;
    const float soft = (symbol - level.offset) * SOFT_UNIT / level.gain;

    index++;
    if ((at % STATUS_PERIOD) == (STATUS_PERIOD - 1))
        return false;

    const size_t place = at - (at / STATUS_PERIOD);
    symbols[place] =
        static_cast<int8_t>(std::min(std::max(soft, -127.0f), 127.0f));

    if (place == (SYNC_SYMBOLS + NID_SYMBOLS - 1))
        return readNid();
    if (place < (LDU_SYMBOLS - 1))
        return false;

    index = SEARCHING;
    sync.clearPeak();
    return true;
}

bool Demodulator::readNid()
{
    uint64_t word = 0;

    for (size_t i = 0; i < NID_SYMBOLS; i++) {
        const int soft = symbols[SYNC_SYMBOLS + i];
        const bool outer = (soft > (2 * SOFT_UNIT))
                        || (soft < (-2 * SOFT_UNIT));
        word = (word << 2) | ((soft < 0) ? 2 : 0) | (outer ? 1 : 0);
    }

    const bool good = identifier.decode(word);
    if (good
        && ((identifier.unit() == UnitId::VOICE_1)
            || (identifier.unit() == UnitId::VOICE_2)))
        return false;

    index = SEARCHING;
    sync.clearPeak();
    return good;
}

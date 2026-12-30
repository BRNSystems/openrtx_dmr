/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/MskModulator.hpp"

#include <cmath>

constexpr float MskModulator::AMPLITUDE;

MskModulator::MskModulator(const uint8_t *bits, const size_t count)
    : bits(bits), count(count), bit(0), third(0), phase(0), last(false)
{
}

MskModulator::~MskModulator()
{
}

size_t MskModulator::read(int16_t *samples, const size_t wanted)
{
    size_t given = 0;

    while ((given < wanted) && (bit < count)) {
        const bool now = ((bits[bit / 8] << (bit % 8)) & 0x80) != 0;
        const uint8_t step = (now != last) ? PHASE_HIGH : PHASE_LOW;

        samples[given] = static_cast<int16_t>(
            AMPLITUDE * sinf(6.2831853f * phase / PHASE_TURN));
        given++;

        // The tone changes inside of a sample: the part of each
        third += 3;
        if (third < SAMPLES_3_BITS) {
            phase = (phase + step) % PHASE_TURN;
            continue;
        }

        third -= SAMPLES_3_BITS;
        bit++;
        last = now;
        uint8_t next = PHASE_LOW;
        if (bit < count) {
            const bool after = ((bits[bit / 8] << (bit % 8)) & 0x80) != 0;
            next = (after != last) ? PHASE_HIGH : PHASE_LOW;
        }
        phase = (phase + ((step * (3 - third)) + (next * third)) / 3)
              % PHASE_TURN;
    }

    return given;
}

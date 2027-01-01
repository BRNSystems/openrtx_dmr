/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/Rs41Demodulator.hpp"

#include <cstring>

Rs41Demodulator::Rs41Demodulator() : slicer(syncword(), SYNC_BITS)
{
    reset();
}

Rs41Demodulator::~Rs41Demodulator()
{
}

std::array<int8_t, Rs41Demodulator::SYNC_BITS> Rs41Demodulator::syncword()
{
    std::array<int8_t, SYNC_BITS> symbols;

    for (size_t i = 0; i < SYNC_BITS; i++)
        symbols[i] = ((rs41_header[i / 8] >> (i % 8)) & 1) ? 1 : -1;

    return symbols;
}

void Rs41Demodulator::reset()
{
    slicer.reset();
    bits = 0;
    length = 0;
}

bool Rs41Demodulator::takeBit(const bool bit)
{
    uint8_t &byte = frame[bits / 8];
    byte = static_cast<uint8_t>(byte >> 1);
    if (bit)
        byte |= 0x80;

    bits++;
    if (bits == ((RS41_TYPE_OFFSET + 1U) * 8U))
        length = rs41_frameLength(frame[RS41_TYPE_OFFSET]);

    return bits >= (length * 8U);
}

bool Rs41Demodulator::update(const int16_t *samples, const size_t count,
                             struct sondeData *data)
{
    using Event = decltype(slicer)::Event;
    bool ready = false;

    for (size_t i = 0; i < count; i++) {
        const Event event = slicer.update(samples[i]);
        if (event == Event::NONE)
            continue;

        if (event == Event::SYNC) {
            memcpy(frame.data(), rs41_header, RS41_HEADER_BYTES);
            bits = SYNC_BITS;
            length = RS41_LONG_BYTES;
            continue;
        }

        if (takeBit(event == Event::ONE) == false)
            continue;

        slicer.release();
        if (rs41_decode(frame.data(), length, data) == 0)
            ready = true;
    }

    return ready;
}

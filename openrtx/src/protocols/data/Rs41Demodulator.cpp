/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/Rs41Demodulator.hpp"

#include <cstdlib>
#include <cstring>

Rs41Demodulator::Rs41Demodulator() : synchronizer(syncword())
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
    correlator.reset();
    synchronizer.reset();
    dsp_resetState(dc);
    strength = 0;
    filled = 0;
    high = 0;
    low = 0;
    bits = 0;
    length = 0;
    phase = 0;
    inverted = false;
    locked = false;
}

void Rs41Demodulator::search(const int16_t sample)
{
    const size_t oldest = (correlator.index() + 1) % SYNC_SAMPLES;
    strength -= abs(correlator.data()[oldest]);
    strength += abs(sample);
    correlator.sample(sample);

    if (filled < SYNC_SAMPLES)
        filled++;
    if (locked || (filled < SYNC_SAMPLES))
        return;

    const int32_t threshold = (strength / static_cast<int32_t>(SAMPLES_PER_BIT))
                            * SYNC_THRESHOLD / 100;
    const int8_t found = synchronizer.update(correlator, threshold, -threshold);
    if (found == 0)
        return;

    // The peak was one of the last samples: the next bit is still to come
    phase = static_cast<uint8_t>(synchronizer.samplingIndex());
    const auto levels = correlator.maxDeviation(phase);
    high = levels.first << LEVEL_SHIFT;
    low = levels.second * (1 << LEVEL_SHIFT);
    inverted = (found < 0);
    memcpy(frame.data(), rs41_header, RS41_HEADER_BYTES);
    bits = SYNC_BITS;
    length = RS41_LONG_BYTES;
    locked = true;
}

bool Rs41Demodulator::slice(const int16_t sample)
{
    const bool above = (sample * (1 << (LEVEL_SHIFT + 1))) > (high + low);
    int32_t &level = above ? high : low;
    level += sample - (level >> LEVEL_SHIFT);

    uint8_t &byte = frame[bits / 8];
    byte = static_cast<uint8_t>(byte >> 1);
    if (above != inverted)
        byte |= 0x80;

    bits++;
    if (bits == ((RS41_TYPE_OFFSET + 1U) * 8U))
        length = rs41_frameLength(frame[RS41_TYPE_OFFSET]);

    return bits >= (length * 8U);
}

bool Rs41Demodulator::update(const int16_t *samples, const size_t count,
                             struct sondeData *data)
{
    bool ready = false;

    for (size_t i = 0; i < count; i++) {
        const int16_t sample = dsp_dcBlockFilter(&dc, samples[i]);
        search(sample);

        if ((locked == false) || (correlator.sampleIndex() != phase))
            continue;
        if (slice(sample) == false)
            continue;

        locked = false;
        synchronizer.reset();
        if (rs41_decode(frame.data(), length, data) == 0)
            ready = true;
    }

    return ready;
}

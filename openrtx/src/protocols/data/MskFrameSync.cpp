/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/MskFrameSync.hpp"

/*
 * Audio samples of a number of bits, rounded.
 */
static uint32_t samplesOf(const uint32_t bits)
{
    return ((bits * MskDemodulator::SAMPLES_3_BITS) + 1) / 3;
}

MskFrameSync::MskFrameSync(const uint64_t sync, const uint8_t syncBits,
                           const uint8_t payloadBits)
    : payload{}
    , age{}
    , sync(sync)
    , syncBits(syncBits)
    , payloadBits(payloadBits)
    , state(State::HUNTING)
    , bit(0)
    , syncAt(0)
    , best(0.0f)
    , phaseRe(0.0f)
    , phaseIm(0.0f)
{
    for (size_t i = 0; i < syncBits; i++)
        age[i] = samplesOf(i);
}

MskFrameSync::~MskFrameSync()
{
}

float MskFrameSync::correlate(const MskDemodulator &demodulator, float *re,
                              float *im) const
{
    const uint32_t now = demodulator.now();
    int32_t sumRe = 0;
    int32_t sumIm = 0;
    float energy = 1.0f; // Silence is not alike

    for (size_t i = 0; i < syncBits; i++) {
        const struct MskDemodulator::point &p = demodulator.at(now - age[i]);
        const bool one = ((sync >> i) & 1) != 0;
        sumRe += one ? p.re : -p.re;
        sumIm += one ? p.im : -p.im;
        energy += static_cast<float>((p.re * p.re) + (p.im * p.im));
    }

    *re = static_cast<float>(sumRe);
    *im = static_cast<float>(sumIm);
    return ((*re * *re) + (*im * *im)) / (energy * syncBits);
}

bool MskFrameSync::readBit(const MskDemodulator &demodulator)
{
    const uint32_t when = syncAt + samplesOf(bit + 1);
    if (static_cast<int32_t>(demodulator.now() - when) < 0)
        return false;

    const struct MskDemodulator::point &p = demodulator.at(when);
    const uint8_t mask = 0x80 >> (bit % 8);
    const float along = (p.re * phaseRe) + (p.im * phaseIm);
    float sign = -1.0f;
    if (along > 0.0f) {
        payload[bit / 8] |= mask;
        sign = 1.0f;
    } else {
        payload[bit / 8] &= ~mask;
    }

    // Follow the phase: a sender whose clock is off turns it slowly
    phaseRe += TRACKING * ((sign * p.re) - phaseRe);
    phaseIm += TRACKING * ((sign * p.im) - phaseIm);

    bit++;
    return bit == payloadBits;
}

bool MskFrameSync::update(const MskDemodulator &demodulator)
{
    if (state == State::READING) {
        // One a sample catches up with the time taken to choose
        if (readBit(demodulator) == false)
            return false;
        state = State::HUNTING;
        return true;
    }

    // Until one is found every other sample will do: a match lasts for some
    if ((state == State::HUNTING) && ((demodulator.now() & 1) != 0))
        return false;

    float re;
    float im;
    const float like = correlate(demodulator, &re, &im);
    if ((like > THRESHOLD) && ((state == State::HUNTING) || (like > best))) {
        state = State::CHOOSING;
        syncAt = demodulator.now();
        best = like;
        phaseRe = re / syncBits;
        phaseIm = im / syncBits;
    } else if ((state == State::CHOOSING)
               && ((demodulator.now() - syncAt) >= SEARCH)) {
        state = State::READING;
        bit = 0;
    }

    return false;
}

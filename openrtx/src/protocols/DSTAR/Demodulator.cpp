/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Demodulator.hpp"
#include <algorithm>

using namespace DSTAR;

/*
 * Receive filter, a low pass of 2640 Hz: the best of those tried on GMSK of
 * BT 0.5 and 0.35 with the noise of a discriminator.
 */
static constexpr std::array<float, 21> RX_TAPS = {
    0.00148977f,  -0.00022659f, -0.00455042f, -0.01210669f, -0.01773752f,
    -0.01057347f, 0.01988954f,  0.07499557f,  0.14193356f,  0.19740144f,
    0.21896965f,  0.19740144f,  0.14193356f,  0.07499557f,  0.01988954f,
    -0.01057347f, -0.01773752f, -0.01210669f, -0.00455042f, -0.00022659f,
    0.00148977f,
};

/*
 * A sync word as levels, the first bit first.
 */
static constexpr std::array<int8_t, SYNC_BITS> START = {
    // The end of the bit sync, then the frame sync
    -1, 1, -1, 1,  -1, 1, -1, 1, -1, 1,  1,  1,
    -1, 1, 1,  -1, -1, 1, -1, 1, -1, -1, -1, -1,
};
static constexpr std::array<int8_t, SYNC_BITS> RESYNC = {
    1,  -1, 1,  -1, 1,  -1, 1, -1, 1, -1, 1,  1,
    -1, 1,  -1, -1, -1, 1,  1, -1, 1, -1, -1, -1,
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
    filter.reset();
    frameSync.reset();
    dataSync.reset();
    level = { 0.0f, 1.0f, 0.0f };
    lastBits = 0;
    voiceBytes.fill(0);
    dataBytes.fill(0);
    index = 0;
    next = 0;
    last = 0;
    state = State::SEARCH;
    missed = 0;
    confirmed = false;
    window = false;
}

Demodulator::Event Demodulator::sample(const int16_t raw)
{
    const float value = filter(raw);

    if (state == State::SEARCH) {
        search(value);
        return Event::NONE;
    }

    if (confirmed)
        follow(value);

    float symbol;
    Event event = Event::NONE;
    if (clock.update(value, symbol)) {
        const float soft = (symbol - level.offset) * SOFT_UNIT / level.gain;
        event = takeBit(
            static_cast<int8_t>(std::min(std::max(soft, -127.0f), 127.0f)));
    }

    // After the bit, which may have been the last one of an expected sync
    if (confirmed == false)
        search(value);

    return event;
}

void Demodulator::setConfirmed(const bool good)
{
    confirmed = good;
    if (good) {
        frameSync.clearPeak();
        dataSync.clearPeak();
        window = false;
    }
}

softHeader_t &Demodulator::header()
{
    return headerBits;
}

const voice_t &Demodulator::voice() const
{
    return voiceBytes;
}

const data_t &Demodulator::data() const
{
    return dataBytes;
}

size_t Demodulator::place() const
{
    return last;
}

bool Demodulator::hasData() const
{
    // Neither the data sync nor the first half of the end
    static constexpr uint32_t BIT_SYNC = 0xAAAAAA;
    const uint32_t bits = static_cast<uint32_t>(lastBits) & 0xFFFFFF;

    return (last != 0) && (__builtin_popcount(bits ^ BIT_SYNC) > 1);
}

bool Demodulator::isLocked() const
{
    return confirmed;
}

void Demodulator::search(const float value)
{
    const bool start = frameSync.update(value, START, THRESHOLD);
    const bool resync = dataSync.update(value, RESYNC, THRESHOLD);

    // In what may be chance a better sync word takes the place of the first
    const float quality = (state == State::SEARCH) ? 0.0f : level.quality;

    if (start && (frameSync.peak().quality > quality)) {
        level = frameSync.peak();
        clock.start(frameSync.elapsed(), value);
        state = State::HEADER;
        index = 0;
        confirmed = false;
    } else if (resync && (state != State::HEADER)
               && (dataSync.peak().quality > quality)) {
        level = dataSync.peak();
        clock.start(dataSync.elapsed(), value);
        state = State::FRAMES;
        index = 0;
        next = 1;
        missed = 0;
        confirmed = false;
    }
}

void Demodulator::follow(const float value)
{
    const bool found = dataSync.update(value, RESYNC, THRESHOLD);

    if (window == false)
        return;

    if (found) {
        const float late = (index == 0) ? 0.0f : SPS;
        const float error = clock.elapsed() - late - dataSync.elapsed();
        clock.adjust(0.5f * error);
        level = dataSync.peak();
        window = false;
    } else if ((index != 0) && (index != (FRAME_BITS - 1))) {
        window = false;
    }
}

Demodulator::Event Demodulator::takeBit(const int8_t soft)
{
    const uint8_t bit = (soft > 0) ? 1 : 0;
    lastBits = (lastBits << 1) | bit;

    if (state == State::HEADER) {
        headerBits[index] = soft;
        index++;
        if (index < HEADER_BITS)
            return Event::NONE;
        state = State::FRAMES;
        index = 0;
        next = 0;
        missed = 0;
        return Event::HEADER;
    }

    static constexpr uint64_t LAST_MASK = (1ULL << LAST_BITS) - 1;
    if (__builtin_popcountll((lastBits ^ LAST_FRAME) & LAST_MASK)
        <= MAX_LAST_ERRORS) {
        state = State::SEARCH;
        confirmed = false;
        return Event::END;
    }

    static constexpr size_t VOICE_BITS = 8 * VOICE_BYTES;
    if (index == 0) {
        voiceBytes.fill(0);
        dataBytes.fill(0);
    }
    if (index < VOICE_BITS)
        voiceBytes[index / 8] |= bit << (index % 8);
    else
        dataBytes[(index - VOICE_BITS) / 8] |= bit << (index % 8);
    index++;

    if ((next == 0) && (index == (FRAME_BITS - 1))) {
        window = true;
        dataSync.clearPeak();
    }

    return (index == FRAME_BITS) ? endFrame() : Event::NONE;
}

Demodulator::Event Demodulator::endFrame()
{
    index = 0;
    last = next;
    next = (next + 1) % SYNC_PERIOD;
    if (last != 0)
        return Event::FRAME;

    const uint32_t bits = static_cast<uint32_t>(lastBits) & 0xFFFFFF;
    if (__builtin_popcount(bits ^ DATA_SYNC) <= MAX_SYNC_ERRORS) {
        missed = 0;
        confirmed = true;
        return Event::FRAME;
    }

    missed++;
    if (confirmed && (missed < MAX_MISSED))
        return Event::FRAME;

    state = State::SEARCH;
    confirmed = false;
    frameSync.clearPeak();
    dataSync.clearPeak();
    return Event::LOST;
}

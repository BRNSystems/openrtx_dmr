/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/Beacon406Receiver.hpp"

#include <algorithm>
#include <cstring>

/// What a frame starts with (C/S T.001, 2.2.4): 15 ones and 000101111, for a
/// self-test 011010000.
static constexpr uint32_t SYNC = 0xFFFE2F;
static constexpr uint8_t SYNC_BITS = 24;
static constexpr uint8_t SYNC_TAIL = 8; ///< Inverted in a self-test.

Beacon406Receiver::Beacon406Receiver()
    : bits({ static_cast<float>(2 * HALF_BIT) / DECIMATION, SYNC, SYNC_BITS,
             SYNC_TAIL, BEACON406_BITS })
    , last{}
{
    reset();
}

Beacon406Receiver::~Beacon406Receiver()
{
}

void Beacon406Receiver::reset()
{
    bits.reset();
    line.fill(0);
    newSum = 0;
    oldSum = 0;
    lineSum = 0;
    twice = 0;
    pos = 0;
    skipped = 0;
}

bool Beacon406Receiver::sample(const int16_t in)
{
    const int32_t half = line[(pos + LINE - HALF_BIT) % LINE];
    const int32_t whole = line[(pos + LINE - (2 * HALF_BIT)) % LINE];

    newSum += in - half;
    oldSum += half - whole;
    lineSum += in - line[pos];
    line[pos] = in;
    pos = (pos + 1) % LINE;

    // The mean phase of a half bit less that of the one before: the sum of
    // a half bit of the sums over a half bit of the frequency
    twice += newSum - oldSum;

    skipped++;
    if (skipped < DECIMATION)
        return false;
    skipped = 0;

    // Without the offset of the carrier, which adds up too
    static constexpr int32_t WEIGHT = HALF_BIT * HALF_BIT;
    const int32_t offset = (lineSum / static_cast<int32_t>(LINE)) * WEIGHT;
    const int32_t value = (offset - twice) / SCALE;
    const int16_t clipped = static_cast<int16_t>(
        std::max<int32_t>(INT16_MIN, std::min<int32_t>(INT16_MAX, value)));
    if (!bits.update(clipped))
        return false;

    std::array<uint8_t, BEACON406_BYTES> frame;
    memcpy(frame.data(), bits.frame(), frame.size());
    return beacon406_decode(frame.data(), bits.isTailInverted(), &last) == 0;
}

bool Beacon406Receiver::update(const int16_t *samples, const size_t count)
{
    bool found = false;

    for (size_t i = 0; i < count; i++) {
        if (sample(samples[i]))
            found = true;
    }

    return found;
}

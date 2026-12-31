/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/BiphaseReceiver.hpp"

#include <cstdlib>

BiphaseReceiver::BiphaseReceiver(const struct Format &format) : format(format)
{
    for (size_t i = 0; i < format.syncBits; i++)
        ages[i] = static_cast<uint16_t>((i * format.bitSamples) + 0.5f);
    reset();
}

BiphaseReceiver::~BiphaseReceiver()
{
}

void BiphaseReceiver::reset()
{
    history.fill(0);
    data.fill(0);
    best = 0;
    slope = 0;
    age = 0.0f;
    head = 0;
    bits = 0;
    waited = 0;
    lastBits = 0;
    receiving = false;
    inverted = false;
    tailInverted = false;
}

bool BiphaseReceiver::isEven(const bool bodyInverted, const bool tailInverted,
                             const int32_t all) const
{
    const int32_t least = all / (format.syncBits * WEAK_PARTS);
    size_t weak = 0;

    for (size_t i = 0; i < format.syncBits; i++) {
        const bool one = ((format.sync >> i) & 1U) != 0;
        const bool turned = (i < format.tailBits) ? tailInverted : bodyInverted;
        const int32_t value = at(ages[i]);
        if (((one != turned) ? value : -value) < least)
            weak++;
    }

    return weak <= (format.syncBits / WEAK_ONE_OF);
}

void BiphaseReceiver::search()
{
    int32_t body = 0;
    int32_t tail = 0;
    int32_t all = 0;

    for (size_t i = 0; i < format.syncBits; i++) {
        const int32_t value = at(ages[i]);
        const int32_t match = ((format.sync >> i) & 1U) ? value : -value;
        ((i < format.tailBits) ? tail : body) += match;
        all += abs(value);
    }

    const int32_t sum = abs(body) + abs(tail);
    const bool found = ((sum * ALL_PARTS) >= (all * RIGHT_PARTS))
                    && (all >= (format.syncBits * LEVEL_MIN));
    if (found && (sum > best) && isEven(body < 0, tail < 0, all)) {
        best = sum;
        waited = 0;
        inverted = (body < 0);
        tailInverted = (format.tailBits > 0) && ((tail < 0) != inverted);
        return;
    }

    if (best == 0)
        return;

    waited++;
    if (waited < (HOLD * format.bitSamples))
        return;

    receiving = true;
    best = 0;
    bits = 0;
    age = waited - format.bitSamples;
    data.fill(0);
}

bool BiphaseReceiver::receive()
{
    age += 1.0f;
    if (age < SIDE)
        return false;

    const size_t middle = static_cast<size_t>(age + 0.5f);
    const int32_t value = at(middle);
    const bool negative = (value < 0);
    const bool bit = (negative == inverted);

    // Between two equal bits the slopes on both sides of a bit are alike
    // when the clock is right
    if ((bits >= 2) && (((lastBits >> 1) & 1U) == bit) && (slope != 0)) {
        const float step = STEP * format.bitSamples;
        age -= (slope > 0) ? step : -step;
    }
    slope = at(middle - SIDE) - at(middle + SIDE);
    if (negative)
        slope = -slope;

    lastBits = static_cast<uint8_t>((lastBits << 1) | (bit ? 1 : 0));
    if (bit)
        data[bits / 8] |= 0x80 >> (bits % 8);
    bits++;
    age -= format.bitSamples;
    if (bits < format.frameBits)
        return false;

    receiving = false;
    return true;
}

bool BiphaseReceiver::update(const int16_t value)
{
    if (head == HISTORY)
        head = 0;
    history[head] = value;
    head++;

    if (receiving)
        return receive();

    search();
    return false;
}

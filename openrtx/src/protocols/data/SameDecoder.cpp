/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/SameDecoder.hpp"

#include <algorithm>
#include <cstring>

/// ZCZC as the last 32 bits, low bit of each character first.
static constexpr uint32_t START_BITS = 0x435A435A;

SameDecoder::SameDecoder()
    : bursts{}
    , last{}
    , slicer(MARK_HZ, SPACE_HZ, BIT_SAMPLES, WINDOW)
    , shift(0)
    , waited(0)
    , burstCount(0)
    , length(0)
    , end(0)
    , charBits(0)
    , badChars(0)
    , receiving(false)
    , sure(false)
{
}

SameDecoder::~SameDecoder()
{
}

bool SameDecoder::accept(const Text &text, const bool isSure)
{
    struct sameAlert alert;
    const int size = same_parse(text.data(), &alert);

    if ((size < 0) || (strncmp(text.data(), last.data(), size) == 0))
        return false;

    last.fill('\0');
    std::copy_n(text.begin(), size, last.begin());
    sure = isSure;
    return true;
}

bool SameDecoder::takeAny()
{
    const size_t count = burstCount;

    burstCount = 0;
    for (size_t i = 0; i < count; i++) {
        if (accept(bursts[i], false))
            return true;
    }

    return false;
}

bool SameDecoder::endBurst()
{
    receiving = false;
    waited = 0;
    burstCount++;

    if ((burstCount == 2) && (bursts[0] == bursts[1]))
        return accept(bursts[0], true);
    if (burstCount < BURSTS)
        return false;

    Text vote;
    for (size_t i = 0; i < vote.size(); i++) {
        const uint8_t a = static_cast<uint8_t>(bursts[0][i]);
        const uint8_t b = static_cast<uint8_t>(bursts[1][i]);
        const uint8_t c = static_cast<uint8_t>(bursts[2][i]);
        vote[i] = static_cast<char>((a & b) | (a & c) | (b & c));
    }

    struct sameAlert alert;
    if (same_parse(vote.data(), &alert) < 0)
        return takeAny();

    burstCount = 0;
    return accept(vote, true);
}

bool SameDecoder::takeChar(const char c)
{
    const uint8_t code = static_cast<uint8_t>(c);
    Text &burst = bursts[burstCount];

    burst[length] = c;
    length++;
    if ((c == '+') && (end == SAME_HEADER_MAX))
        end = std::min<size_t>(length + SAME_AFTER_PLACES, SAME_HEADER_MAX);

    if ((code < ' ') || (code > '~'))
        badChars++;
    else
        badChars = 0;

    return (length >= end) || (badChars >= BAD_CHARS);
}

bool SameDecoder::takeBit(const bool bit)
{
    shift = (shift >> 1) | (bit ? 0x80000000U : 0U);

    if (receiving) {
        charBits++;
        if (charBits < 8)
            return false;
        charBits = 0;
        return takeChar(static_cast<char>(shift >> 24)) && endBurst();
    }

    if (__builtin_popcount(shift ^ START_BITS) > START_ERRORS)
        return false;

    Text &burst = bursts[burstCount];
    burst.fill('\0');
    std::copy_n(SAME_START, SAME_START_LENGTH, burst.begin());
    length = SAME_START_LENGTH;
    end = SAME_HEADER_MAX;
    charBits = 0;
    badChars = 0;
    receiving = true;
    return false;
}

bool SameDecoder::sample(const float in)
{
    if (slicer.update(in))
        return takeBit(slicer.bit());

    if (receiving || (burstCount == 0))
        return false;

    waited++;
    return (waited > WAIT_SAMPLES) && takeAny();
}

bool SameDecoder::update(const int16_t *samples, const size_t count)
{
    bool found = false;

    for (size_t i = 0; i < count; i++) {
        if (sample(samples[i]))
            found = true;
    }

    return found;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/SelcallDecoder.hpp"

#include <algorithm>
#include <cmath>

constexpr float SelcallDecoder::MIN_LEVEL;
constexpr float SelcallDecoder::MIN_PURITY;

std::array<float, SELCALL_TONES>
SelcallDecoder::coefficients(const uint8_t standard)
{
    std::array<float, SELCALL_TONES> k;

    for (size_t i = 0; i < k.size(); i++) {
        const float hz = selcall_toneHz(standard, i);
        k[i] = 2.0f * cosf(2.0f * static_cast<float>(M_PI) * hz / SAMPLE_RATE);
    }

    return k;
}

SelcallDecoder::SelcallDecoder(const uint8_t standard)
    : coeffs(coefficients(standard)), goertzel(coeffs), lastId{}
{
    // Looks that see mostly the tone: about one for each hop of it. Senders
    // are off by some, and the filters of a radio smear the ends
    const uint16_t hops = selcall_toneMs(standard) / (1000 * HOP / SAMPLE_RATE);
    minLooks = (hops + 1) / 2;
    maxLooks = hops + (hops / 2) + 1;
    reset();
}

SelcallDecoder::~SelcallDecoder()
{
}

void SelcallDecoder::reset()
{
    block.fill(0);
    digits.fill('\0');
    filled = 0;
    looks = 0;
    misses = 0;
    count = 0;
    tone = NO_TONE;
    lastDigit = NO_TONE;
}

bool SelcallDecoder::update(const int16_t *samples, const size_t count)
{
    bool found = false;

    if (minLooks == 0)
        return false;

    for (size_t i = 0; i < count; i++) {
        block[BLOCK - HOP + filled] = samples[i];
        filled++;
        if (filled < HOP)
            continue;

        found |= step(findTone());
        std::copy(block.begin() + HOP, block.end(), block.begin());
        filled = 0;
    }

    return found;
}

int8_t SelcallDecoder::findTone()
{
    float energy = 0.0f;
    for (int16_t sample : block)
        energy += static_cast<float>(sample) * sample;

    if (energy < (MIN_LEVEL * MIN_LEVEL * BLOCK))
        return NO_TONE;

    goertzel.reset();
    goertzel.samples(block.data(), BLOCK);

    int8_t best = 0;
    float bestPower = 0.0f;
    for (size_t i = 0; i < SELCALL_TONES; i++) {
        const float power = goertzel.power(i);
        if (power > bestPower) {
            bestPower = power;
            best = i;
        }
    }

    // A pure tone has all the energy: |X|^2 = energy * BLOCK / 2
    const float purity = (2.0f * bestPower) / (energy * BLOCK);
    return (purity >= MIN_PURITY) ? best : NO_TONE;
}

void SelcallDecoder::endTone()
{
    const bool valid = (looks >= minLooks) && (looks <= maxLooks);
    const bool repeat = (tone == SELCALL_REPEAT_TONE);
    const int8_t digit = repeat ? lastDigit : tone;

    if (valid && (digit != NO_TONE) && (count < SELCALL_DIGITS)) {
        digits[count] = '0' + digit;
        count++;
        lastDigit = digit;
    } else {
        // Start over, a sixth tone included: that is another system
        count = 0;
        lastDigit = NO_TONE;
    }

    tone = NO_TONE;
    looks = 0;
    misses = 0;
}

bool SelcallDecoder::step(const int8_t found)
{
    if ((found != NO_TONE) && (found == tone)) {
        looks += misses + 1;
        misses = 0;
        return false;
    }

    // Between two tones a look may see neither, or a third one in the click
    if ((tone != NO_TONE) && (found == NO_TONE) && (misses < MISSES_MAX)) {
        misses++;
        return false;
    }

    if (tone != NO_TONE)
        endTone();

    tone = found;
    looks = (found != NO_TONE) ? 1 : 0;
    if (found != NO_TONE)
        return false;

    // Silence, speech: the sequence is over
    const bool complete = (count == SELCALL_DIGITS);
    if (complete)
        lastId = digits;
    count = 0;
    lastDigit = NO_TONE;
    return complete;
}

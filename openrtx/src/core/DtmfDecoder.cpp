/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/DtmfDecoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

constexpr size_t DtmfDecoder::DIGITS_MAX;
constexpr uint16_t DtmfDecoder::GAP_MS;
constexpr float DtmfDecoder::MIN_LEVEL;
constexpr float DtmfDecoder::MIN_PURITY;
constexpr float DtmfDecoder::MAX_TWIST;
constexpr float DtmfDecoder::MIN_LEAD;

static constexpr std::array<float, 8> TONES_HZ = {
    697.0f, 770.0f, 852.0f, 941.0f, 1209.0f, 1336.0f, 1477.0f, 1633.0f,
};

/// Digits by low tone, then high tone.
static constexpr char KEYS[] = "123A456B789C*0#D";

static std::array<float, 8> coefficients(const float sampleRate)
{
    std::array<float, 8> k;

    for (size_t i = 0; i < k.size(); i++)
        k[i] = 2.0f * cosf(2.0f * static_cast<float>(M_PI) * TONES_HZ[i]
                           / sampleRate);

    return k;
}

const std::array<float, DtmfDecoder::TONES> DtmfDecoder::COEFFS =
    coefficients(SAMPLE_RATE);

DtmfDecoder::DtmfDecoder() : goertzel(COEFFS)
{
    reset();
}

DtmfDecoder::~DtmfDecoder()
{
}

void DtmfDecoder::reset()
{
    block.fill(0);
    heard.fill('\0');
    filled = 0;
    quietMs = 0;
    looks = 0;
    misses = 0;
    current = '\0';
}

bool DtmfDecoder::update(const int16_t *samples, const size_t count)
{
    bool added = false;

    for (size_t i = 0; i < count; i++) {
        block[BLOCK - HOP + filled] = samples[i];
        filled++;
        if (filled < HOP)
            continue;

        added |= step(findDigit());
        std::copy(block.begin() + HOP, block.end(), block.begin());
        filled = 0;
    }

    return added;
}

char DtmfDecoder::findDigit()
{
    // Hann window: a tone 1.5 % off, as allowed, stays in its filter. The
    // cosine comes from the recurrence cos(n + 1) = 2 cos(1) cos(n) - cos(n - 1)
    static const float step = cosf(2.0f * static_cast<float>(M_PI) / BLOCK);
    float cosine = 1.0f;
    float previous = step;
    float energy = 0.0f;
    for (size_t i = 0; i < BLOCK; i++) {
        const float value = block[i] * (0.5f - (0.5f * cosine));
        const float next = (2.0f * step * cosine) - previous;
        previous = cosine;
        cosine = next;
        windowed[i] = static_cast<int16_t>(value);
        energy += value * value;
    }

    // The window leaves 3/8 of the energy
    if (energy < (0.375f * MIN_LEVEL * MIN_LEVEL * BLOCK))
        return '\0';

    goertzel.reset();
    goertzel.samples(windowed.data(), BLOCK);

    std::array<size_t, 2> best;
    std::array<float, 2> power;
    for (size_t group = 0; group < 2; group++) {
        float second = 0.0f;
        best[group] = 0;
        power[group] = 0.0f;
        for (size_t i = 0; i < GROUP; i++) {
            const float p = goertzel.power((group * GROUP) + i);
            if (p > power[group]) {
                second = power[group];
                power[group] = p;
                best[group] = i;
            } else {
                second = std::max(second, p);
            }
        }
        if (power[group] < (MIN_LEAD * second))
            return '\0';
    }

    if ((power[0] > (MAX_TWIST * power[1]))
        || (power[1] > (MAX_TWIST * power[0])))
        return '\0';

    // Pure tones have all the energy: |X|^2 = energy * BLOCK / 2 without the
    // window, 2/3 of that with it
    const float purity = (3.0f * (power[0] + power[1])) / (energy * BLOCK);
    if (purity < MIN_PURITY)
        return '\0';

    return KEYS[(best[0] * GROUP) + best[1]];
}

void DtmfDecoder::add(const char digit)
{
    size_t length = strlen(heard.data());

    if (quietMs >= GAP_MS) {
        heard.fill('\0');
        length = 0;
    }
    if (length == DIGITS_MAX) {
        std::copy(heard.begin() + 1, heard.end(), heard.begin());
        length--;
    }
    heard[length] = digit;
}

bool DtmfDecoder::step(const char found)
{
    if ((current != '\0') && (found == current)) {
        misses = 0;
        if (looks < LOOKS_MIN) {
            looks++;
            if (looks == LOOKS_MIN) {
                add(current);
                quietMs = 0;
                return true;
            }
        }
        return false;
    }

    // Between looks of a digit in noise one may fail
    if ((looks >= LOOKS_MIN) && (misses < (MISSES_END - 1))) {
        misses++;
        return false;
    }

    current = found;
    looks = (found != '\0') ? 1 : 0;
    misses = 0;
    quietMs = std::min<uint16_t>(quietMs + (1000 * HOP / SAMPLE_RATE), GAP_MS);

    return false;
}

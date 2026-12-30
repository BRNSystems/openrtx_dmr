/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/FastShaper.hpp"
#include "core/utils.h"
#include <algorithm>
#include <cmath>

using namespace M17;

static constexpr size_t FRAME_LENGTH = 1920; ///< 40 ms at 48 kHz.
static constexpr float ROLL_OFF = 0.5f;
static constexpr int FIT_ROUNDS = 2;

/*
 * Root raised cosine with a roll-off of 0.5 and a peak of 1, at a time in
 * symbols. The formula divides zero by zero at 0 and at half a symbol.
 */
static float rootRaisedCosine(const float time)
{
    static constexpr float PI = 3.14159265f;
    static constexpr float PEAK = 1.0f - ROLL_OFF + (4.0f * ROLL_OFF / PI);

    if (fabsf(time) < 1e-4f)
        return 1.0f;

    const float at = 4.0f * ROLL_OFF * time;
    if (fabsf(fabsf(at) - 1.0f) < 1e-4f) {
        const float angle = PI / (4.0f * ROLL_OFF);
        return (ROLL_OFF / sqrtf(2.0f))
             * (((1.0f + (2.0f / PI)) * sinf(angle))
                + ((1.0f - (2.0f / PI)) * cosf(angle)))
             / PEAK;
    }

    return (sinf(PI * time * (1.0f - ROLL_OFF))
            + (at * cosf(PI * time * (1.0f + ROLL_OFF))))
         / (PI * time * (1.0f - (at * at))) / PEAK;
}

FastShaper::FastShaper() : format(nullptr)
{
    txPulse.fill(0.0f);
    rxPulse.fill(0.0f);
    reset();
}

FastShaper::~FastShaper()
{
}

void FastShaper::setFormat(const FastFormat &newFormat)
{
    if (format == &newFormat)
        return;

    format = &newFormat;
    const float spacing = format->spacing();
    for (size_t i = 0; i < txPulse.size(); i++)
        txPulse[i] = rootRaisedCosine(i / spacing);
    for (size_t i = 0; i < rxPulse.size(); i++)
        rxPulse[i] = rootRaisedCosine(2.0f * i / (spacing * PHASES));
}

void FastShaper::reset()
{
    loaded.fill(false);
    tracking = false;
    lastShift = 0;
    current = 0;
    position = 0;
}

void FastShaper::load(const int8_t *symbols)
{
    unload();
    std::copy_n(symbols, format->symbols, sent[current].begin());
    loaded[current] = true;
}

void FastShaper::unload()
{
    current ^= 1;
    loaded[current] = false;
    position = 0;
}

float FastShaper::next()
{
    if (format == nullptr)
        return 0.0f;

    const int spacing = format->spacing();
    const int reach = REACH * spacing;
    float sum = 0.0f;

    for (size_t back = 0; back < 2; back++) {
        const size_t which = current ^ back;
        if (!loaded[which])
            continue;

        // Of the symbols, those whose pulse has begun and not ended
        const int time = position + (back * FRAME_LENGTH) - DELAY
                       - format->start;
        const int first = std::max(0, DIV_ROUND_UP(time - reach, spacing));
        const int last = std::min(format->symbols - 1,
                                  (time + reach) / spacing);
        if ((time + reach) < 0)
            continue;
        for (int i = first; i <= last; i++)
            sum += sent[which][i] * txPulse[abs(time - (i * spacing))];
    }

    position++;
    return sum / ((1 << format->symbolBits) - 1);
}

float FastShaper::take(const int16_t *baseband, const int shift, float *symbols,
                       const size_t every) const
{
    const size_t count = DIV_ROUND_UP(format->symbols, every);
    const int spacing = (format->spacing() * PHASES) / 2;
    const int start = (MARGIN * PHASES) + ((format->start * PHASES) / 2)
                    + shift;
    const int reach = REACH * spacing;

    // Matched filter, only where the symbols are
    float sum = 0.0f;
    float power = 0.0f;
    for (size_t i = 0; i < count; i++) {
        const int center = start + (i * every * spacing);
        const int first = DIV_ROUND_UP(center - reach, PHASES);
        const int last = std::min<int>((center + reach) / PHASES,
                                       FRAME_SAMPLES - 1);
        float value = 0.0f;
        for (int s = first; s <= last; s++)
            value += baseband[s] * rxPulse[abs(center - (s * PHASES))];

        symbols[i] = value;
        sum += value;
        power += value * value;
    }

    // All levels are as frequent as each other: from that offset and scale
    const float outer = (1 << format->symbolBits) - 1;
    float offset = sum / count;
    float gain = sqrtf(std::max(0.0f, (power / count) - (offset * offset))
                       * 3.0f / (outer * (outer + 2.0f)));

    // Better: the line through all, each taken as the nearest level
    for (int round = 0; round < FIT_ROUNDS; round++) {
        if (gain < 1.0f)
            return -1.0f;

        float sumL = 0.0f;
        float sumLL = 0.0f;
        float sumLS = 0.0f;
        for (size_t i = 0; i < count; i++) {
            const float half = (symbols[i] - offset) / (2.0f * gain);
            float level = (2.0f * floorf(half)) + 1.0f;
            level = std::min(std::max(level, -outer), outer);
            sumL += level;
            sumLL += level * level;
            sumLS += level * symbols[i];
        }
        gain = ((count * sumLS) - (sumL * sum))
             / ((count * sumLL) - (sumL * sumL));
        offset = (sum - (gain * sumL)) / count;
    }
    if (!(gain >= 1.0f))
        return -1.0f;

    float distance = 0.0f;
    for (size_t i = 0; i < count; i++) {
        symbols[i] = (symbols[i] - offset) / gain;
        float level = (2.0f * floorf(symbols[i] / 2.0f)) + 1.0f;
        level = std::min(std::max(level, -outer), outer);
        distance += (symbols[i] - level) * (symbols[i] - level);
    }

    return distance / count;
}

constexpr size_t FastShaper::FRAME_SAMPLES;

bool FastShaper::find(const int16_t *baseband, float *symbols)
{
    static constexpr int SEARCH = 12;    ///< One and a half samples each way.
    static constexpr size_t ENOUGH = 180; ///< Symbols for the coarse steps.

    // The sampling point of the sync word is good to a sample, not enough here
    // From frame to frame it hardly moves
    int best = lastShift;
    float least = -1.0f;
    for (int step = tracking ? 2 : 4; step > 0; step /= 2) {
        const int range = (step == 4) ? SEARCH : step;
        const int middle = best;
        // The coarse steps do with fewer symbols: this is most of the work
        const size_t every = (step == 1) ? 1 : (format->symbols / ENOUGH);
        if (step == 1)
            least = -1.0f;
        for (int shift = middle - range; shift <= (middle + range);
             shift += step) {
            const float distance = take(baseband, shift, symbols, every);
            if ((distance >= 0.0f) && ((least < 0.0f) || (distance < least))) {
                least = distance;
                best = shift;
            }
        }
    }

    // Not run away, on a frame of noise
    if ((least < 0.0f) || (abs(best) > (2 * SEARCH))) {
        tracking = false;
        lastShift = 0;
        return false;
    }

    tracking = true;
    lastShift = best;
    return take(baseband, best, symbols, 1) >= 0.0f;
}

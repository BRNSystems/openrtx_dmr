/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/OokReader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

static constexpr float NOISE_START = 6000.0f; ///< Before any was heard.
static constexpr float NOISE_MIN = 200.0f;    ///< No signal path at all.
static constexpr float NOISE_RISE = 0.25f;    ///< Share taken of a block.
static constexpr float NOISE_FALL = 0.004f;   ///< A carrier lowers it: slow.
static constexpr float BIAS_RATE = 0.016f;    ///< Share taken of a block.
static constexpr float SPAN = 5.0f;           ///< Histogram, of the noise.
static constexpr float STEADY = 0.35f;        ///< Step, share of the noise.
static constexpr float REACH_MIN = 0.25f;     ///< Tolerance, sensitivity 0.
static constexpr float REACH_STEP = 0.07f;    ///< More for each step of it.
static constexpr float WINDOW_MIN = 0.30f;    ///< Share of the noise.
static constexpr float JITTER_REACH = 3.5f;   ///< Window, of the jitter.
static constexpr float JITTER_RATE = 0.02f;   ///< Share taken of a sample.
static constexpr float LEVEL_RATE = 0.05f;    ///< The same, for the level.
static constexpr uint32_t US_PER_S = 1000000;

OokReader::OokReader(const uint32_t rate) : rate(rate)
{
    setSensitivity(LEVEL_DEFAULT);
    reset();
}

OokReader::~OokReader()
{
}

void OokReader::reset()
{
    histogram.fill(0);
    noise = NOISE_START;
    jitter = NOISE_START;
    window = NOISE_START;
    onScore = ON_SCORE + ON_WIDTH;
    score = 0.0f;
    length = 0;
    doubt = 0;
    last = 0;
    level = 0;
    bias = 0.0f;
    on = false;
    idle = true;
    started = false;
}

void OokReader::setSensitivity(const uint8_t level)
{
    reach = REACH_MIN + REACH_STEP * ((level < LEVEL_MAX) ? level : LEVEL_MAX);
}

/*
 * The noise of the receiver without a carrier: it is always about the same
 * and a carrier only lowers it, so rises are followed fast, falls slowly.
 */
void OokReader::followNoise(const int16_t *samples, const size_t count)
{
    int32_t total = 0;
    for (size_t i = 0; i < count; i++)
        total += samples[i];

    // The converter's own offset: next to it the noise looks too large
    const float middle = static_cast<float>(total) / count;
    bias += (middle - bias) * (started ? BIAS_RATE : 1.0f);
    started = true;

    const int centre = static_cast<int>(bias);
    uint32_t sum = 0;
    for (size_t i = 0; i < count; i++)
        sum += abs(samples[i] - centre);

    const float mean = static_cast<float>(sum) / count;
    noise += (mean - noise) * ((mean > noise) ? NOISE_RISE : NOISE_FALL);
    noise = std::max(noise, NOISE_MIN);
}

/*
 * The level of the carrier is the value most often held from one sample to
 * the next. The histogram forgets half of what it had at each block.
 */
void OokReader::findLevel(const int16_t *samples, const size_t count)
{
    const int steady = static_cast<int>(noise * STEADY);
    const int size = static_cast<int>(noise * 2.0f * SPAN / BINS) + 1;
    const int lowest = static_cast<int>(bias)
                     - size * static_cast<int>(BINS / 2);

    for (uint16_t &bin : histogram)
        bin /= 2;

    int before = last;
    for (size_t i = 0; i < count; i++) {
        const int now = samples[i];
        const int bin = (now - lowest) / size;
        if ((abs(now - before) < steady) && (now >= lowest)
            && (bin < static_cast<int>(BINS)))
            histogram[bin]++;
        before = now;
    }

    // Three bins at a time: the level may lie between two
    size_t best = 1;
    uint32_t most = 0;
    for (size_t i = 1; i < (BINS - 1); i++) {
        const uint32_t sum = histogram[i - 1] + 2U * histogram[i]
                           + histogram[i + 1];
        if (sum > most) {
            most = sum;
            best = i;
        }
    }
    if (most == 0)
        return;

    const uint32_t weight = histogram[best - 1] + histogram[best]
                          + histogram[best + 1];
    const int32_t lean = histogram[best + 1] - histogram[best - 1];
    const int32_t centre = lowest + static_cast<int>(best) * size + size / 2;
    level = centre + lean * size / static_cast<int32_t>(weight);
}

/*
 * A strong carrier hardly moves: a window as narrow as that lets less noise
 * pass for a carrier.
 */
void OokReader::setWindow()
{
    jitter = std::min(jitter, noise * reach);
    window = std::max(jitter * JITTER_REACH, noise * WINDOW_MIN);
    window = std::min(window, noise * reach);
    onScore = ON_SCORE + ON_WIDTH * window / noise;
}

/*
 * One sample: evidence for the other state adds up, evidence against it
 * takes it down to 0 at most. The change happened where it last was 0.
 */
bool OokReader::step(const int16_t sample)
{
    const float distance = fabsf(static_cast<float>(sample - level));
    const float away = distance / window;
    const float near = std::max(1.0f - away * away, -AGAINST_MAX);

    length++;
    score += on ? -near : near;
    if (score <= 0.0f) {
        score = 0.0f;
        doubt = 0;
        if (on) {
            jitter += (distance - jitter) * JITTER_RATE;
            level += (sample - level) * LEVEL_RATE;
        }
        return false;
    }

    doubt++;
    return score >= (on ? OFF_SCORE : onScore);
}

int16_t OokReader::takeTime(const uint32_t length)
{
    const uint64_t us = (static_cast<uint64_t>(length) * US_PER_S + rate / 2)
                      / rate;
    const int16_t time = (us < TIME_MAX) ? static_cast<int16_t>(us) : TIME_MAX;

    return on ? time : -time;
}

size_t OokReader::process(const int16_t *samples, const size_t count,
                          int16_t *times, const size_t max)
{
    size_t found = 0;

    if (count == 0)
        return 0;

    followNoise(samples, count);
    findLevel(samples, count);
    setWindow();

    const uint32_t longest = static_cast<uint32_t>(
        static_cast<uint64_t>(TIME_MAX) * rate / US_PER_S);

    for (size_t i = 0; i < count; i++) {
        const bool change = step(samples[i]);

        if (change) {
            if (!idle && (found < max))
                times[found++] = takeTime(length - doubt);
            length = doubt;
            on = !on;
            idle = false;
            score = 0.0f;
            doubt = 0;
        } else if (!on && !idle && (length >= longest)) {
            if (found < max)
                times[found++] = -TIME_MAX;
            idle = true;
        }
    }
    last = samples[count - 1];

    return found;
}

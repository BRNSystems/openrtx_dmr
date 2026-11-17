/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/dtmf.h"
#include <math.h>

#define AMPLITUDE 6000.0f ///< Of each tone: the sum stays below 12000.
#define TWO_PI 6.28318530717958647692

static const uint16_t LOW_HZ[] = { 697, 770, 852, 941 };
static const uint16_t HIGH_HZ[] = { 1209, 1336, 1477, 1633 };

/* Keypad layout: row picks the low tone, column the high one */
static const char KEYPAD[4][4] = {
    { '1', '2', '3', 'A' },
    { '4', '5', '6', 'B' },
    { '7', '8', '9', 'C' },
    { '*', '0', '#', 'D' },
};

bool dtmf_frequencies(const char digit, uint16_t *low, uint16_t *high)
{
    char c = ((digit >= 'a') && (digit <= 'd')) ? (digit - 'a' + 'A') : digit;

    for (size_t row = 0; row < 4; row++) {
        for (size_t col = 0; col < 4; col++) {
            if (KEYPAD[row][col] == c) {
                *low = LOW_HZ[row];
                *high = HIGH_HZ[col];
                return true;
            }
        }
    }

    return false;
}

bool dtmf_valid(const char *digits, const size_t len)
{
    uint16_t low, high;

    for (size_t i = 0; i < len; i++) {
        if (dtmf_frequencies(digits[i], &low, &high) == false)
            return false;
    }

    return len > 0;
}

static uint32_t phaseStep(const uint16_t freq, const uint32_t sampleRate)
{
    return (uint32_t)((4294967296.0 * freq) / sampleRate);
}

/*
 * Set up the tones of the digit at gen->index.
 */
static void startDigit(struct dtmf_generator *gen)
{
    uint16_t low = 0, high = 0;

    dtmf_frequencies(gen->digits[gen->index], &low, &high);
    gen->step[0] = phaseStep(low, gen->sampleRate);
    gen->step[1] = phaseStep(high, gen->sampleRate);
    gen->phase[0] = 0;
    gen->phase[1] = 0;
    gen->sample = 0;
}

bool dtmf_init(struct dtmf_generator *gen, const char *digits, const size_t len,
               const uint32_t sampleRate)
{
    if (dtmf_valid(digits, len) == false)
        return false;

    gen->digits = digits;
    gen->len = len;
    gen->sampleRate = sampleRate;
    gen->toneSamples = (sampleRate * DTMF_TONE_MS) / 1000;
    gen->gapSamples = (sampleRate * DTMF_GAP_MS) / 1000;
    gen->leadSamples = (sampleRate * DTMF_LEAD_MS) / 1000;
    gen->index = 0;
    gen->lead = true;
    gen->sample = 0;
    return true;
}

static int16_t toneSample(struct dtmf_generator *gen)
{
    float sum = 0.0f;

    for (size_t i = 0; i < 2; i++) {
        float phase = (float)(gen->phase[i] * (TWO_PI / 4294967296.0));
        sum += AMPLITUDE * sinf(phase);
        gen->phase[i] += gen->step[i];
    }

    return (int16_t)sum;
}

size_t dtmf_render(struct dtmf_generator *gen, int16_t *out, const size_t count)
{
    size_t n = 0;

    while ((n < count) && (gen->index < gen->len)) {
        if (gen->lead) {
            out[n++] = 0;
            if (++gen->sample >= gen->leadSamples) {
                gen->lead = false;
                startDigit(gen);
            }
            continue;
        }

        bool tone = gen->sample < gen->toneSamples;
        out[n++] = tone ? toneSample(gen) : 0;

        if (++gen->sample >= (gen->toneSamples + gen->gapSamples)) {
            gen->index++;
            if (gen->index < gen->len)
                startDigit(gen);
        }
    }

    return n;
}

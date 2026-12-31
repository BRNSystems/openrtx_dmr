/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/mic_comp.h"

#define GAIN_ONE 256U    ///< Gain 1.
#define STEP_SAMPLES 16U ///< Samples of one gain, 2 ms at 8 kHz.
#define LEVEL_SHIFT 8    ///< Fraction of struct micComp.level.
#define RELEASE_SHIFT 6  ///< The level falls by 1/64 in 2 ms, 128 ms.
#define PEAK_KEPT 12000U ///< Speech of this peak keeps its level.
#define PAUSE_PEAK 150U  ///< Below, a pause: never raised.
#define SPEECH_PEAK 500U ///< From here on speech: raised in full.

static const uint16_t gainMax[MIC_COMP_NUM] = {
    [MIC_COMP_OFF] = GAIN_ONE,
    [MIC_COMP_LIGHT] = GAIN_ONE * 2,
    [MIC_COMP_MEDIUM] = GAIN_ONE * 4,
    [MIC_COMP_STRONG] = GAIN_ONE * 8,
};

static uint32_t squareRoot(uint32_t x)
{
    uint32_t root = 0;

    for (uint32_t bit = 1UL << 30; bit != 0; bit >>= 2) {
        if (x >= (root + bit)) {
            x -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }

    return root;
}

void micComp_reset(struct micComp *c)
{
    c->level = 0;
    c->gain = GAIN_ONE;
}

/*
 * Two to one around PEAK_KEPT: the gain is the square root of the distance.
 */
static uint32_t gainFor(const uint32_t peak, const uint32_t most)
{
    if (peak <= PAUSE_PEAK)
        return GAIN_ONE;

    uint32_t gain = squareRoot((PEAK_KEPT << 16) / peak);
    if (gain > most)
        gain = most;
    if (peak >= SPEECH_PEAK)
        return gain;

    // Between a pause and speech, so that nothing switches
    return GAIN_ONE
         + (gain - GAIN_ONE) * (peak - PAUSE_PEAK) / (SPEECH_PEAK - PAUSE_PEAK);
}

/*
 * The level goes up with the samples at once, and down slowly.
 */
static void follow(struct micComp *c, const int16_t *samples,
                   const size_t count)
{
    uint32_t peak = 0;

    for (size_t i = 0; i < count; i++) {
        const int32_t sample = samples[i];
        const uint32_t size = (uint32_t)((sample < 0) ? -sample : sample);
        if (size > peak)
            peak = size;
    }

    peak <<= LEVEL_SHIFT;
    c->level -= c->level >> RELEASE_SHIFT;
    if (peak > c->level)
        c->level = peak;
}

static int16_t limited(const int32_t sample)
{
    if (sample > INT16_MAX)
        return INT16_MAX;

    return (int16_t)((sample < INT16_MIN) ? INT16_MIN : sample);
}

void micComp_apply(struct micComp *c, const uint8_t mode, int16_t *samples,
                   const size_t count)
{
    if ((mode == MIC_COMP_OFF) || (mode >= MIC_COMP_NUM))
        return;

    for (size_t done = 0; done < count; done += STEP_SAMPLES) {
        int16_t *part = samples + done;
        const size_t left = count - done;
        const size_t len = (left < STEP_SAMPLES) ? left : STEP_SAMPLES;

        follow(c, part, len);
        const int32_t from = c->gain;
        const int32_t to = (int32_t)gainFor(c->level >> LEVEL_SHIFT,
                                            gainMax[mode]);

        // From one gain to the next within the step: no clicks
        for (size_t i = 0; i < len; i++) {
            const int32_t gain = from
                               + (to - from) * (int32_t)(i + 1) / (int32_t)len;
            part[i] = limited(part[i] * gain / (int32_t)GAIN_ONE);
        }
        c->gain = (uint16_t)to;
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/voice_level.h"
#include <stdlib.h>

#define GAIN_ONE 256U        ///< Gain 1.
#define GAIN_MIN 128U        ///< Automatic: -6 dB at least,
#define GAIN_MAX 2048U       ///< and +18 dB at most.
#define TARGET_PEAK 12000U   ///< Peak of a frame the automatic gain aims at.
#define SPEECH_PEAK 400U     ///< Below, a pause: the gain stays.
#define RISE_SHIFT 6         ///< Gain rises by 1/64 a frame, 7 dB a second.

static const uint16_t fixedGains[VOICE_LEVEL_NUM] = {
    [VOICE_LEVEL_AS_SENT] = GAIN_ONE,
    [VOICE_LEVEL_AUTO] = GAIN_ONE,
    [VOICE_LEVEL_M6DB] = GAIN_ONE / 2,
    [VOICE_LEVEL_P6DB] = GAIN_ONE * 2,
    [VOICE_LEVEL_P12DB] = GAIN_ONE * 4,
};

void voiceLevel_reset(struct voiceLevel *v)
{
    v->gain = GAIN_ONE;
}

static uint32_t peakOf(const int16_t *samples, const size_t count)
{
    uint32_t peak = 0;

    for (size_t i = 0; i < count; i++) {
        const uint32_t level = abs(samples[i]);
        if (level > peak)
            peak = level;
    }

    return peak;
}

/*
 * The gain after a frame: down at once to what its peak allows, up slowly.
 */
static uint32_t follow(const uint32_t gain, const uint32_t peak)
{
    if (peak < SPEECH_PEAK)
        return gain;

    uint32_t wanted = TARGET_PEAK * GAIN_ONE / peak;
    if (wanted > GAIN_MAX)
        wanted = GAIN_MAX;
    if (wanted < GAIN_MIN)
        wanted = GAIN_MIN;

    const uint32_t risen = gain + (gain >> RISE_SHIFT);
    return (wanted < risen) ? wanted : risen;
}

void voiceLevel_apply(struct voiceLevel *v, const uint8_t mode,
                      int16_t *samples, const size_t count)
{
    if ((mode == VOICE_LEVEL_AS_SENT) || (mode >= VOICE_LEVEL_NUM)
        || (count == 0))
        return;

    const int32_t from = v->gain;
    int32_t to = fixedGains[mode];
    if (mode == VOICE_LEVEL_AUTO)
        to = follow(v->gain, peakOf(samples, count));

    // From one gain to the other within the frame: no steps to be heard
    for (size_t i = 0; i < count; i++) {
        const int32_t gain = from
                           + (to - from) * (int32_t)(i + 1) / (int32_t)count;
        int32_t sample = samples[i] * gain / (int32_t)GAIN_ONE;

        if (sample > INT16_MAX)
            sample = INT16_MAX;
        else if (sample < INT16_MIN)
            sample = INT16_MIN;
        samples[i] = sample;
    }

    v->gain = to;
}

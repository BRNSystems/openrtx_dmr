/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_VOLUME_GAIN

#include <stdlib.h>
#include "core/volume.h"

/*
 * Gains are in half dB here: three are a step of the DAC, four one of the
 * line output.
 */
#define DAC_STEP 3
#define LINE_STEP 4
#define TOP (VOLUME_DAC_MAX * DAC_STEP)

static const uint8_t ranges[VOLUME_RANGES] = {
    [VOLUME_RANGE_FULL] = 183, // To -45 dB, the lowest of the DAC that is on
    [VOLUME_RANGE_60] = 120,
    [VOLUME_RANGE_45] = 90,
    [VOLUME_RANGE_30] = 60,
};

/*
 * The gain so far below the top, made of the line output and the DAC. Three
 * steps near the lowest gain of the DAC cannot be made: the next lower one.
 */
static struct volumeGain fineGain(int below)
{
    struct volumeGain gain;
    int dac;

    do {
        gain.line = (uint8_t)((DAC_STEP - (below % DAC_STEP)) % DAC_STEP);
        dac = (TOP - below - (gain.line * LINE_STEP)) / DAC_STEP;
        below++;
    } while (dac <= VOLUME_DAC_OFF);

    gain.dac = (int8_t)dac;
    return gain;
}

struct volumeGain volume_gain(const settings_t *s, const uint8_t volume)
{
    struct volumeGain gain = { .dac = VOLUME_DAC_OFF, .line = 0 };

    if (volume < VOLUME_OFF_BELOW)
        return gain;

    const int down = UINT8_MAX - volume;
    const int below = (down * ranges[s->volumeRange])
                    / (UINT8_MAX - VOLUME_OFF_BELOW);

    if (s->volumeFine != 0)
        return fineGain(below);

    if (s->volumeRange == VOLUME_RANGE_FULL)
        gain.dac = (int8_t)((volume / 4) - 32);
    else
        gain.dac = (int8_t)(VOLUME_DAC_MAX - (below / DAC_STEP));

    return gain;
}

bool volume_moved(const uint8_t applied, const uint8_t volume)
{
    if (volume == applied)
        return false;

    if ((volume == 0) || (volume == UINT8_MAX))
        return true;

    return abs((int)volume - (int)applied) > 1;
}

#endif // CONFIG_VOLUME_GAIN

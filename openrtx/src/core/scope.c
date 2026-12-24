/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/scope.h"
#include "core/utils.h"

#define HZ_PER_MHZ 1000000U

/*
 * Bin steps, from a fine look at one channel to a wide look at a band.
 */
static const uint32_t stepsHz[] = {
    5000, 6250, 10000, 12500, 25000, 50000, 100000,
};

static const uint8_t binCounts[] = {
    32,
    64,
    SCOPE_BINS_MAX,
};

uint8_t scope_stepCount(void)
{
    return ARRAY_SIZE(stepsHz);
}

uint32_t scope_stepHz(const uint8_t index)
{
    if (index >= ARRAY_SIZE(stepsHz))
        return stepsHz[SCOPE_STEP_DEFAULT];

    return stepsHz[index];
}

uint8_t scope_binCountCount(void)
{
    return ARRAY_SIZE(binCounts);
}

uint8_t scope_binCount(const uint8_t index)
{
    if (index >= ARRAY_SIZE(binCounts))
        return binCounts[SCOPE_BINS_DEFAULT];

    return binCounts[index];
}

freq_t scope_firstFreq(const freq_t center, const uint32_t step,
                       const uint8_t bins)
{
    const uint32_t below = (bins / 2) * step;

    if (center < below)
        return 0;

    return center - below;
}

freq_t scope_binFreq(const struct scopeSweep *sweep, const uint8_t bin)
{
    return sweep->first + (bin * sweep->step);
}

bool scope_inBand(const freq_t freq, const hwInfo_t *hw)
{
    const uint32_t mhz = freq / HZ_PER_MHZ;
    const bool vhf = hw->vhf_band && (mhz >= hw->vhf_minFreq)
                  && (mhz < hw->vhf_maxFreq);
    const bool uhf = hw->uhf_band && (mhz >= hw->uhf_minFreq)
                  && (mhz < hw->uhf_maxFreq);

    return vhf || uhf;
}

void scope_updatePeaks(int8_t *peak, const int8_t *level, const size_t bins)
{
    for (size_t i = 0; i < bins; i++) {
        int16_t held = peak[i] - SCOPE_PEAK_DECAY;

        if ((level[i] == SCOPE_NO_LEVEL) || (held < level[i]))
            held = level[i];

        peak[i] = (int8_t)held;
    }
}

int scope_strongest(const int8_t *level, const size_t bins)
{
    int best = -ENOENT;

    for (size_t i = 0; i < bins; i++) {
        if (level[i] == SCOPE_NO_LEVEL)
            continue;
        if ((best < 0) || (level[i] > level[best]))
            best = (int)i;
    }

    return best;
}

freq_t scope_roundToStep(const freq_t freq, const uint32_t step)
{
    return ((freq + (step / 2)) / step) * step;
}

uint16_t scope_barHeight(const int8_t level, const uint16_t height)
{
    const int16_t span = SCOPE_TOP_DBM - SCOPE_FLOOR_DBM;
    int16_t above = level - SCOPE_FLOOR_DBM;

    if (above <= 0)
        return 0;
    if (above > span)
        above = span;

    return (uint16_t)((above * height + (span / 2)) / span);
}

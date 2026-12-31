/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/safe_start.h"
#include "core/utils.h"

#define MS_PER_S 1000U

/// Seconds, by enum safeStartTime.
static const uint16_t times[] = { 10, 30, 60, 120, 300 };

/// Highest volume of 255, by enum safeStartVolume.
static const uint8_t volumes[] = { 26, 64, 128 };

BUILD_ASSERT(ARRAY_SIZE(times) == SAFE_START_TIMES, everyChoiceHasATime);
BUILD_ASSERT(ARRAY_SIZE(volumes) == SAFE_START_VOLUMES, everyChoiceHasAVolume);

uint16_t safeStart_left(struct safeStartHold *hold, const settings_t *settings,
                        const uint32_t now, const bool ptt)
{
    const uint8_t choice = settings->safeStartTime;
    const uint32_t ms = times[(choice < SAFE_START_TIMES) ? choice : 0]
                      * MS_PER_S;
    const uint32_t uptime = now - hold->since;

    if ((settings->safeStart == SAFE_START_OFF) || ptt || (uptime >= ms))
        hold->over = true;

    if (hold->over)
        return 0;

    return (uint16_t)((ms - uptime + MS_PER_S - 1U) / MS_PER_S);
}

bool safeStart_holdsTx(const settings_t *settings, const uint16_t left)
{
    return (left != 0)
        && ((settings->safeStart == SAFE_START_NO_TX)
            || (settings->safeStart == SAFE_START_BOTH));
}

uint8_t safeStart_volume(const settings_t *settings, const uint16_t left,
                         const uint8_t volume)
{
    const uint8_t choice = settings->safeStartVolume;
    const uint8_t cap = volumes[(choice < SAFE_START_VOLUMES) ? choice : 0];

    if ((left == 0) || (settings->safeStart < SAFE_START_QUIET))
        return volume;

    return (volume < cap) ? volume : cap;
}

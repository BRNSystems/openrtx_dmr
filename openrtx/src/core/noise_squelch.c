/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/noise_squelch.h"

#define THRESHOLD_TOP 70 ///< Threshold of the lowest level.
#define THRESHOLD_STEP 3 ///< Threshold change per level.

uint8_t noiseSql_threshold(uint8_t level)
{
    if (level < NOISE_SQL_LEVEL_MIN)
        level = NOISE_SQL_LEVEL_MIN;
    if (level > NOISE_SQL_LEVEL_MAX)
        level = NOISE_SQL_LEVEL_MAX;

    return THRESHOLD_TOP - ((level - NOISE_SQL_LEVEL_MIN) * THRESHOLD_STEP);
}

bool noiseSql_update(const bool open, const uint8_t noise,
                     const uint8_t threshold)
{
    if (open)
        return noise <= (threshold + NOISE_SQL_HYSTERESIS);

    return noise < threshold;
}

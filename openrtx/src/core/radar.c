/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/radar.h"
#include <math.h>

#define DEG_RAD 0.01745329f

static const uint32_t RANGES[RADAR_RANGES] = {
    500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000, 500000,
};

uint32_t radar_range(const size_t index)
{
    return RANGES[index];
}

size_t radar_rangeFor(const uint32_t distance)
{
    size_t index = 0;

    while ((index < (RADAR_RANGES - 1U)) && (RANGES[index] < distance))
        index++;

    return index;
}

bool radar_place(const uint32_t distance, const uint16_t bearing,
                 const uint16_t up, const uint32_t range, const uint16_t radius,
                 int16_t *x, int16_t *y)
{
    const bool inside = distance <= range;
    const float out = inside ? ((float)distance * radius / (float)range) :
                               (float)radius;
    const float angle = ((float)bearing - (float)up) * DEG_RAD;

    *x = (int16_t)lroundf(out * sinf(angle));
    *y = (int16_t)lroundf(-out * cosf(angle));
    return inside;
}

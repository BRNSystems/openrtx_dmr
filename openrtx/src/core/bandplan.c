/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/bandplan.h"
#include "core/utils.h"

#define KHZ 1000UL
#define MHZ 1000000UL

/**
 * A repeater output sub-band: lower edge included, upper excluded.
 */
struct subBand {
    uint32_t lower;
    uint32_t upper;
    int32_t shift;
    uint8_t region;
};

/*
 * Values from the public band plans, docs/specs/repeater-shift.md: IARU
 * Region 1 VHF Managers Handbook (2 m and 70 cm band plans), the ARRL band
 * plans, the WIA band plan. National plans differ: verify.
 */
static const struct subBand subBands[] = {
    { 145575 * KHZ, 145800 * KHZ, -600 * (int32_t)KHZ, BANDPLAN_REGION_1 },
    { 438650 * KHZ, 439425 * KHZ, -7600 * (int32_t)KHZ, BANDPLAN_REGION_1 },
    { 145200 * KHZ, 145500 * KHZ, -600 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 146610 * KHZ, 147000 * KHZ, -600 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 147000 * KHZ, 147400 * KHZ, 600 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 147600 * KHZ, 148000 * KHZ, -600 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 442000 * KHZ, 445000 * KHZ, 5000 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 447000 * KHZ, 450000 * KHZ, -5000 * (int32_t)KHZ, BANDPLAN_REGION_2 },
    { 146625 * KHZ, 147000 * KHZ, -600 * (int32_t)KHZ, BANDPLAN_REGION_3 },
    { 147025 * KHZ, 147400 * KHZ, 600 * (int32_t)KHZ, BANDPLAN_REGION_3 },
    { 438000 * KHZ, 440000 * KHZ, -5000 * (int32_t)KHZ, BANDPLAN_REGION_3 },
};

/// Usual 70 cm offset per region: 7.6 MHz in Region 1, 5 MHz elsewhere.
static const uint32_t uhfOffset[BANDPLAN_REGIONS] = {
    [BANDPLAN_REGION_1] = 7600 * KHZ,
    [BANDPLAN_REGION_2] = 5000 * KHZ,
    [BANDPLAN_REGION_3] = 5000 * KHZ,
};

int32_t bandplan_shift(const uint32_t rx, const uint8_t region)
{
    for (size_t i = 0; i < ARRAY_SIZE(subBands); i++) {
        const struct subBand *b = &subBands[i];

        if ((b->region == region) && (rx >= b->lower) && (rx < b->upper))
            return b->shift;
    }

    return 0;
}

uint32_t bandplan_offset(const uint32_t rx, const uint8_t region)
{
    if (region >= BANDPLAN_REGIONS)
        return 0;

    if ((rx >= 144 * MHZ) && (rx < 148 * MHZ))
        return 600 * KHZ;

    if ((rx >= 420 * MHZ) && (rx < 450 * MHZ))
        return uhfOffset[region];

    return 0;
}

uint8_t bandplan_direction(const uint32_t rx, const uint32_t tx)
{
    if (tx > rx)
        return SHIFT_PLUS;

    if (tx < rx)
        return SHIFT_MINUS;

    return SHIFT_SIMPLEX;
}

uint8_t bandplan_nextDirection(const uint8_t dir)
{
    return (dir + 1) % SHIFT_DIRECTIONS;
}

uint32_t bandplan_txFrequency(const uint32_t rx, const uint8_t dir,
                              const uint32_t offset)
{
    switch (dir) {
        case SHIFT_PLUS:
            return rx + offset;
        case SHIFT_MINUS:
            return rx - offset;
        default:
            return rx;
    }
}

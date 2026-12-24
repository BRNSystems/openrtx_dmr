/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/foxhunt.h"
#include "core/utils.h"

struct pitchRange {
    uint16_t low;  ///< Pitch at the squelch level, Hz.
    uint16_t high; ///< Pitch at FOXHUNT_TOP_DBM and above, Hz.
};

/*
 * Ranges the speaker reproduces; the default spans two octaves.
 */
static const struct pitchRange pitchRanges[] = {
    { .low = 400, .high = 1600 },
    { .low = 600, .high = 2400 },
    { .low = 300, .high = 3000 },
};

uint8_t foxhunt_pitchRangeCount(void)
{
    return ARRAY_SIZE(pitchRanges);
}

void foxhunt_pitchRange(const uint8_t range, uint16_t *low, uint16_t *high)
{
    uint8_t index = range;

    if (index >= ARRAY_SIZE(pitchRanges))
        index = FOXHUNT_PITCH_DEFAULT;

    *low = pitchRanges[index].low;
    *high = pitchRanges[index].high;
}

uint16_t foxhunt_pitch(const rssi_t level, const rssi_t squelch,
                       const uint8_t range)
{
    uint16_t low;
    uint16_t high;

    foxhunt_pitchRange(range, &low, &high);

    if (level < squelch)
        return 0;
    if ((level >= FOXHUNT_TOP_DBM) || (squelch >= FOXHUNT_TOP_DBM))
        return high;

    const int32_t span = FOXHUNT_TOP_DBM - squelch;
    const int32_t above = level - squelch;
    const int32_t rise = ((high - low) * above + (span / 2)) / span;

    return (uint16_t)(low + rise);
}

void foxhunt_reset(struct foxhunt *fox)
{
    memset(fox, 0, sizeof(*fox));
}

bool foxhunt_update(struct foxhunt *fox, const rssi_t level, const gps_t *gps)
{
    if (fox->hasMax && (level <= fox->max))
        return false;

    fox->max = level;
    fox->hasMax = true;
    fox->hasMaxPos = (gps != NULL) && gps_hasPosition(gps);
    if (fox->hasMaxPos) {
        fox->maxLat = gps->latitude;
        fox->maxLon = gps->longitude;
    }

    return true;
}

bool foxhunt_beepDue(struct foxhunt *fox, const long long now)
{
    if (now < fox->nextBeep)
        return false;

    fox->nextBeep = now + FOXHUNT_BEEP_PERIOD_MS;
    return true;
}

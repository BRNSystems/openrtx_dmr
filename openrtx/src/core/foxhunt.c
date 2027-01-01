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
    uint16_t high; ///< Pitch at the top level and above, Hz.
};

#define EAR_SPAN_MIN 6.0f ///< The range shows at least so many dB.
#define EAR_LEAK 0.004f   ///< Either end closes in by this part, per tone.

/*
 * Ranges the speaker reproduces; the default spans two octaves.
 */
static const struct pitchRange pitchRanges[] = {
    { .low = 400, .high = 1600 },
    { .low = 600, .high = 2400 },
    { .low = 300, .high = 3000 },
};

static const rssi_t topDbm[] = {
    -40,
    -30,
    -50,
    -60,
};

static const uint16_t periodMs[] = {
    600,
    300,
    1000,
    1500,
};

static const uint8_t volumes[] = {
    FOXHUNT_VOLUME_FOLLOW, 25, 50, 75, 100,
};

uint8_t foxhunt_topCount(void)
{
    return ARRAY_SIZE(topDbm);
}

rssi_t foxhunt_topDbm(const uint8_t index)
{
    if (index >= ARRAY_SIZE(topDbm))
        return topDbm[FOXHUNT_TOP_DEFAULT];

    return topDbm[index];
}

uint8_t foxhunt_periodCount(void)
{
    return ARRAY_SIZE(periodMs);
}

uint16_t foxhunt_periodMs(const uint8_t index)
{
    if (index >= ARRAY_SIZE(periodMs))
        return periodMs[FOXHUNT_PERIOD_DEFAULT];

    return periodMs[index];
}

uint8_t foxhunt_volumeCount(void)
{
    return ARRAY_SIZE(volumes);
}

uint8_t foxhunt_volume(const uint8_t index)
{
    if (index >= ARRAY_SIZE(volumes))
        return volumes[FOXHUNT_VOLUME_DEFAULT];

    return volumes[index];
}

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
                       const rssi_t top, const uint8_t range)
{
    uint16_t low;
    uint16_t high;

    foxhunt_pitchRange(range, &low, &high);

    if (level < squelch)
        return 0;
    if ((level >= top) || (squelch >= top))
        return high;

    const int32_t span = top - squelch;
    const int32_t above = level - squelch;
    const int32_t rise = ((high - low) * above + (span / 2)) / span;

    return (uint16_t)(low + rise);
}

void foxhunt_earAdd(struct foxhuntEar *ear, const rssi_t level)
{
    if (ear->count < UINT16_MAX) {
        ear->sum += level;
        ear->count++;
    }
}

uint16_t foxhunt_earPitch(struct foxhuntEar *ear, const rssi_t squelch,
                          const uint8_t range)
{
    uint16_t low;
    uint16_t high;

    if (ear->count == 0)
        return 0;

    const float level = (float)ear->sum / (float)ear->count;
    ear->sum = 0;
    ear->count = 0;
    // A pause of the transmitter is no direction: the range stays
    if (level < (float)squelch)
        return 0;

    if (!ear->running) {
        ear->low = level - (EAR_SPAN_MIN / 2.0f);
        ear->high = level + (EAR_SPAN_MIN / 2.0f);
        ear->running = true;
    }

    // They close in slowly, to fit the range to what comes now
    const float span = ear->high - ear->low;
    if (span > EAR_SPAN_MIN) {
        ear->low += EAR_LEAK * span;
        ear->high -= EAR_LEAK * span;
    }
    if (level < ear->low)
        ear->low = level;
    if (level > ear->high)
        ear->high = level;

    foxhunt_pitchRange(range, &low, &high);
    return (uint16_t)((float)low
                      + (((float)(high - low) * (level - ear->low))
                         / (ear->high - ear->low)));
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

bool foxhunt_beepDue(struct foxhunt *fox, const long long now,
                     const uint16_t period)
{
    if (now < fox->nextBeep)
        return false;

    fox->nextBeep = now + period;
    return true;
}

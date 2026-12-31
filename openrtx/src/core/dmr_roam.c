/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dmr_roam.h"

static const uint16_t limits[DMR_ROAM_NUM] = {
    [DMR_ROAM_OFF] = 0,  [DMR_ROAM_10S] = 10, [DMR_ROAM_30S] = 30,
    [DMR_ROAM_1M] = 60,  [DMR_ROAM_2M] = 120, [DMR_ROAM_5M] = 300,
    [DMR_ROAM_10M] = 600,
};

uint32_t dmrRoam_limit(const uint8_t choice, const bool wake)
{
    if ((choice == DMR_ROAM_OFF) || (choice >= DMR_ROAM_NUM))
        return 0;

    const uint32_t ms = limits[choice] * 1000U;
    if (wake && (ms < DMR_ROAM_WAKE_PAUSE_MS))
        return DMR_ROAM_WAKE_PAUSE_MS;

    return ms;
}

static void tuned(struct dmrRoam *r, const uint8_t position,
                  const uint32_t now)
{
    r->position = position;
    r->tunedAt = now;
    r->rssi = INT16_MIN;
    r->heard = false;
}

void dmrRoam_start(struct dmrRoam *r, const uint8_t count,
                   const uint16_t guardMs, const uint16_t lookMs,
                   const bool wake, const uint32_t now)
{
    r->count = count;
    r->guardMs = guardMs;
    r->lookMs = lookMs + (wake ? DMR_ROAM_WAKE_MS : 0);
    r->best = 0;
    r->bestRssi = INT16_MIN;
    // Without a wake-up the one in use was just listened to for long enough
    tuned(r, wake ? 0 : 1, now);
}

uint8_t dmrRoam_look(struct dmrRoam *r, const uint32_t now, const bool heard,
                     const int16_t rssi)
{
    const uint32_t since = now - r->tunedAt;

    if (since < r->guardMs)
        return DMR_ROAM_STAY;

    if (heard) {
        r->heard = true;
        if (rssi > r->rssi)
            r->rssi = rssi;
    }

    if (since < ((uint32_t)r->guardMs + r->lookMs))
        return DMR_ROAM_STAY;

    if (r->heard && (r->position == 0))
        return DMR_ROAM_END;

    if (r->heard && ((r->best == 0) || (r->rssi > r->bestRssi))) {
        r->best = r->position;
        r->bestRssi = r->rssi;
    }

    if ((r->position + 1) >= r->count)
        return DMR_ROAM_END;

    tuned(r, r->position + 1, now);
    return DMR_ROAM_TUNE;
}

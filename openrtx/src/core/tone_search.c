/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tone_search.h"
#include "core/cps.h"

void toneSearch_start(struct toneSearch *ts, const uint32_t now)
{
    ts->probeStart = now;
    ts->index = 0;
    ts->hits = 0;
    ts->state = TONE_SEARCH_RUNNING;
}

void toneSearch_stop(struct toneSearch *ts)
{
    ts->hits = 0;
    ts->state = TONE_SEARCH_IDLE;
}

bool toneSearch_update(struct toneSearch *ts, const bool carrier,
                       const bool detected, const uint32_t now)
{
    if (ts->state != TONE_SEARCH_RUNNING)
        return false;

    // No carrier, no tone to detect: the tone gets its full time later
    if (!carrier) {
        ts->probeStart = now;
        ts->hits = 0;
        return false;
    }

    const uint32_t elapsed = now - ts->probeStart;

    if (elapsed < TONE_SEARCH_SETTLE_MS)
        return false;

    if (detected) {
        ts->hits++;
        if (ts->hits >= TONE_SEARCH_HITS)
            ts->state = TONE_SEARCH_FOUND;
        return false;
    }

    ts->hits = 0;
    if (elapsed < TONE_SEARCH_DWELL_MS)
        return false;

    ts->index = (uint8_t)((ts->index + 1U) % CTCSS_FREQ_NUM);
    ts->probeStart = now;
    return true;
}

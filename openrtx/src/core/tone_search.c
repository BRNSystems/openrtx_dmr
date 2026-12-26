/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tone_search.h"
#include "core/cps.h"
#include "core/dcs.h"

/** Probes: the CTCSS tones, then each DCS code normal and inverted. */
#define DCS_FIRST_PROBE ((uint16_t)CTCSS_FREQ_NUM)
#define PROBE_COUNT ((uint16_t)(CTCSS_FREQ_NUM + (2 * DCS_CODE_NUM)))

void toneSearch_start(struct toneSearch *ts, const uint32_t now,
                      const uint8_t kind)
{
    ts->first = (kind == TONE_SEARCH_DCS) ? DCS_FIRST_PROBE : 0;
    ts->end = (kind == TONE_SEARCH_CTCSS) ? DCS_FIRST_PROBE : PROBE_COUNT;
    ts->probeStart = now;
    ts->index = ts->first;
    ts->hits = 0;
    ts->state = TONE_SEARCH_RUNNING;
}

void toneSearch_probe(const uint16_t index, uint8_t *type, uint8_t *tone)
{
    if (index < DCS_FIRST_PROBE) {
        *type = TONE_CTCSS;
        *tone = (uint8_t)index;
        return;
    }

    const uint16_t dcs = index - DCS_FIRST_PROBE;
    *type = ((dcs & 1U) != 0) ? TONE_DCS_INV : TONE_DCS;
    *tone = (uint8_t)(dcs / 2U);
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
    const uint32_t dwell = (ts->index < DCS_FIRST_PROBE) ?
                               TONE_SEARCH_DWELL_MS :
                               TONE_SEARCH_DCS_DWELL_MS;
    if (elapsed < dwell)
        return false;

    ts->index++;
    if (ts->index >= ts->end)
        ts->index = ts->first;
    ts->probeStart = now;
    return true;
}

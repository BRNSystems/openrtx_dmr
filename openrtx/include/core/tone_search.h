/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TONE_SEARCH_H
#define TONE_SEARCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Time on each CTCSS tone, ms. The AT1846S datasheet gives no detection
 * time: value to confirm on the radio.
 */
#define TONE_SEARCH_DWELL_MS 300

/** Detector readings ignored after a new tone is armed, ms. */
#define TONE_SEARCH_SETTLE_MS 100

/** Readings in a row with the tone detected that end the search. */
#define TONE_SEARCH_HITS 3

/**
 * State of a tone search.
 */
enum toneSearchState {
    TONE_SEARCH_IDLE = 0, ///< Not searching.
    TONE_SEARCH_RUNNING,  ///< Stepping through the CTCSS table.
    TONE_SEARCH_FOUND,    ///< Stopped on the tone of index.
};

/**
 * CTCSS tone search: steps the RX tone detector through ctcss_tone[] while
 * a carrier is received, and stops on the tone it detects.
 */
struct toneSearch {
    uint32_t probeStart; ///< Tick the tone of index was armed at.
    uint8_t index;       ///< Index in ctcss_tone[] being probed or found.
    uint8_t hits;        ///< Readings in a row with the tone detected.
    uint8_t state;       ///< enum toneSearchState.
};

/**
 * Start a search from the first tone of the table; the caller arms the
 * detector on the tone of ts->index.
 *
 * @param ts: the search.
 * @param now: current tick, ms.
 */
void toneSearch_start(struct toneSearch *ts, const uint32_t now);

/**
 * Stop a search, found or not.
 *
 * @param ts: the search.
 */
void toneSearch_stop(struct toneSearch *ts);

/**
 * Follow the detector. Without a carrier the search waits on its tone, the
 * tone's time starting again when the carrier returns.
 *
 * @param ts: the search.
 * @param carrier: RF squelch open.
 * @param detected: the detector reports the tone of ts->index.
 * @param now: current tick, ms.
 * @return true when the caller is to arm the detector on the tone of
 * ts->index, a new tone to probe.
 */
bool toneSearch_update(struct toneSearch *ts, const bool carrier,
                       const bool detected, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // TONE_SEARCH_H

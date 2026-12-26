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

/**
 * Time on each DCS code and polarity, ms: two 171 ms DCS words after the
 * settling time (docs/specs/dcs-search.md). Value to confirm on the radio.
 */
#define TONE_SEARCH_DCS_DWELL_MS 450

/** Detector readings ignored after a new tone is armed, ms. */
#define TONE_SEARCH_SETTLE_MS 100

/** Readings in a row with the tone detected that end the search. */
#define TONE_SEARCH_HITS 3

/**
 * State of a tone search.
 */
enum toneSearchState {
    TONE_SEARCH_IDLE = 0, ///< Not searching.
    TONE_SEARCH_RUNNING,  ///< Stepping through the tones and codes.
    TONE_SEARCH_FOUND,    ///< Stopped on the probe of index.
};

/**
 * What a search looks for, the values of settings_t.toneSearchKind.
 */
enum toneSearchKind {
    TONE_SEARCH_ALL = 0,   ///< CTCSS tones, then DCS codes.
    TONE_SEARCH_CTCSS = 1, ///< CTCSS tones only.
    TONE_SEARCH_DCS = 2,   ///< DCS codes only, both polarities.
    TONE_SEARCH_KINDS,     ///< Number of choices, not a choice.
};

/**
 * Tone search: steps the RX tone detector through CTCSS tones and DCS
 * codes while a carrier is received, and stops on the one it detects. A
 * probe index counts the tones of ctcss_tone[], then each code of
 * dcs_codes[] normal and inverted; toneSearch_probe() reads it.
 */
struct toneSearch {
    uint32_t probeStart; ///< Tick the probe of index was armed at.
    uint16_t index;      ///< Probe being armed or found.
    uint16_t first;      ///< First probe of the search kind.
    uint16_t end;        ///< Probe past the last of the search kind.
    uint8_t hits;        ///< Readings in a row with the tone detected.
    uint8_t state;       ///< enum toneSearchState.
};

/**
 * Start a search from its first probe; the caller arms the detector on the
 * probe of ts->index.
 *
 * @param ts: the search.
 * @param now: current tick, ms.
 * @param kind: what to look for, enum toneSearchKind; an unknown value
 * looks for everything.
 */
void toneSearch_start(struct toneSearch *ts, const uint32_t now,
                      const uint8_t kind);

/**
 * What a probe index stands for.
 *
 * @param index: probe index, as in struct toneSearch.
 * @param type: filled with the enum toneType of core/dcs.h.
 * @param tone: filled with the index in ctcss_tone[] or dcs_codes[].
 */
void toneSearch_probe(const uint16_t index, uint8_t *type, uint8_t *tone);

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
 * @return true when the caller is to arm the detector on the probe of
 * ts->index, a new one.
 */
bool toneSearch_update(struct toneSearch *ts, const bool carrier,
                       const bool detected, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // TONE_SEARCH_H

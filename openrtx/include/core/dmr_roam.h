/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_ROAM_H
#define DMR_ROAM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Roaming between DMR repeaters (docs/specs/dmr-roaming.md): when the one in
 * use is not heard for a while, listen on the others and stay on the
 * strongest. Pure logic: no radio, no clock, no codeplug access.
 */

#define DMR_ROAM_MAX 16U ///< Most repeaters of a group, the one in use too.

/**
 * How long the repeater is not heard before others are tried, setting
 * dmr_roam.
 */
enum dmrRoamTime {
    DMR_ROAM_OFF = 0, ///< It never is.
    DMR_ROAM_10S,     ///< 10 seconds.
    DMR_ROAM_30S,     ///< 30 seconds.
    DMR_ROAM_1M,      ///< 1 minute.
    DMR_ROAM_2M,      ///< 2 minutes.
    DMR_ROAM_5M,      ///< 5 minutes.
    DMR_ROAM_10M,     ///< 10 minutes.
    DMR_ROAM_NUM,     ///< Number of choices, not a choice.
};

/**
 * Times, in ms.
 */
enum dmrRoamMs {
    DMR_ROAM_WAKE_MS = 1100,       ///< More listening after a wake-up burst.
    DMR_ROAM_WAKE_PAUSE_MS = 60000, ///< Least time between wake-up rounds.
};

/**
 * What the caller does after dmrRoam_look().
 */
enum dmrRoamAction {
    DMR_ROAM_STAY = 0, ///< Keep listening.
    DMR_ROAM_TUNE,     ///< Tune the entry at position.
    DMR_ROAM_END,      ///< The round is over: tune the entry at best.
};

/**
 * A round over the repeaters. Entry 0 is the one in use.
 */
struct dmrRoam {
    uint32_t tunedAt; ///< When the entry was tuned, ms.
    uint16_t guardMs; ///< After a retune nothing counts for this long.
    uint16_t lookMs;  ///< Listening time after that.
    int16_t rssi;     ///< Highest level heard on the entry.
    int16_t bestRssi; ///< Of the best entry.
    uint8_t count;    ///< Entries.
    uint8_t position; ///< Entry tuned.
    uint8_t best;     ///< Strongest heard so far, 0 if none.
    bool heard;       ///< The entry was heard.
};

/**
 * @param choice: enum dmrRoamTime.
 * @param wake: repeaters are woken up in each round.
 * @return time without the repeater before a round, ms; 0 for never.
 */
uint32_t dmrRoam_limit(uint8_t choice, bool wake);

/**
 * Begin a round; the caller then tunes the entry at position.
 *
 * @param r: the round.
 * @param count: entries, at least 2.
 * @param guardMs: time after a retune in which nothing counts.
 * @param lookMs: listening time after that.
 * @param wake: start with the repeater in use, woken up: when it is heard
 * the round ends there.
 * @param now: time in ms.
 */
void dmrRoam_start(struct dmrRoam *r, uint8_t count, uint16_t guardMs,
                   uint16_t lookMs, bool wake, uint32_t now);

/**
 * Advance the round.
 *
 * @param r: the round.
 * @param now: time in ms.
 * @param heard: DMR with the colour code of the entry is received.
 * @param rssi: level received, dBm.
 * @return enum dmrRoamAction.
 */
uint8_t dmrRoam_look(struct dmrRoam *r, uint32_t now, bool heard,
                     int16_t rssi);

#ifdef __cplusplus
}
#endif

#endif // DMR_ROAM_H

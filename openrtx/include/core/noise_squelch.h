/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NOISE_SQUELCH_H
#define NOISE_SQUELCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Squelch on the noise of the received audio (docs/specs/noise-squelch.md).
 */

#define NOISE_SQL_LEVEL_MIN 1      ///< Opens on almost anything.
#define NOISE_SQL_LEVEL_MAX 21     ///< Opens on a clean signal only.
#define NOISE_SQL_LEVEL_DEFAULT 10 ///< Default level.
#define NOISE_SQL_HYSTERESIS 3     ///< Closing margin, noise counts.

/**
 * What opens the RF squelch, settings_t.sqlMode.
 */
enum sqlMode {
    SQL_MODE_RSSI = 0, ///< Signal strength, the level in dBm.
    SQL_MODE_NOISE,    ///< Noise of the received audio.
    SQL_MODE_BOTH,     ///< Both at once.
    SQL_MODES,         ///< Number of choices, not a choice.
};

/**
 * The noise reading below which a level opens the squelch.
 *
 * @param level: NOISE_SQL_LEVEL_MIN to NOISE_SQL_LEVEL_MAX, clamped.
 * @return the threshold, in noise counts.
 */
uint8_t noiseSql_threshold(uint8_t level);

/**
 * Next state of the noise squelch.
 *
 * @param open: current state.
 * @param noise: noise reading, lower is cleaner.
 * @param threshold: from noiseSql_threshold().
 * @return the new state, true if open.
 */
bool noiseSql_update(bool open, uint8_t noise, uint8_t threshold);

#ifdef __cplusplus
}
#endif

#endif // NOISE_SQUELCH_H

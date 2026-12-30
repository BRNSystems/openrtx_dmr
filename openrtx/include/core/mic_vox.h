/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MIC_VOX_H
#define MIC_VOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * VOX on the microphone, docs/specs/mic-vox.md: speech keys the transmitter in
 * FM. While the radio waits it listens through an audio loop of its own; on the
 * air the blocks of the transmitter's loop are given to micVox_samples().
 */

#define MIC_VOX_LEVELS 9      ///< Highest vox_level, the most sensitive.
#define MIC_VOX_SETTLE_MS 500 ///< The microphone's own noise at its start.
#define MIC_VOX_QUIET_MS 1000 ///< Silence after micVox_waitQuiet().
#define MIC_VOX_RETRY_MS 500  ///< Between tries to get the microphone.

/**
 * Listen, or stop. To be called again and again from the rtx thread: while
 * wanted, it also takes the microphone back after someone else had it.
 *
 * @param want: listen.
 * @param now: time in ms.
 */
void micVox_listen(const bool want, const uint32_t now);

/**
 * A block of the microphone, at 8 kHz.
 */
void micVox_samples(const int16_t *samples, const size_t count);

/**
 * @param hangMs: silence after speech until it ends.
 * @return true while someone speaks.
 */
bool micVox_active(const uint32_t hangMs);

/**
 * Forget the speech heard, and hear none before MIC_VOX_QUIET_MS of silence:
 * after an over the TX timer ended, a noise that goes on starts no other.
 */
void micVox_waitQuiet(void);

/**
 * Forget the speech heard.
 */
void micVox_reset(void);

#ifdef __cplusplus
}
#endif

#endif // MIC_VOX_H

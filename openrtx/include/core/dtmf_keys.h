/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DTMF_KEYS_H
#define DTMF_KEYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DTMF digits typed while an FM over is on the air (docs/specs/dtmf-keys.md):
 * the UI thread queues them, the FM OpMode sends them through the audio loop
 * (core/audio_loop.h) in place of the microphone.
 */

/**
 * Which keys are DTMF digits during an FM over, setting dtmf_keys.
 */
enum dtmfKeys {
    DTMF_KEYS_NO_HASH = 0, ///< 0 to 9 and *; # is the 1750 Hz tone.
    DTMF_KEYS_ALL,         ///< 0 to 9, * and #.
    DTMF_KEYS_OFF,         ///< None.
    DTMF_KEYS_NUM,         ///< Number of choices, not a choice.
};

/**
 * Queue a digit. When DTMF_KEYS_QUEUE digits wait it is dropped.
 *
 * @param digit: 0-9, *, #, A-D.
 */
void dtmfKeys_press(const char digit);

/**
 * @return true if a digit waits.
 */
bool dtmfKeys_pending(void);

/**
 * Prepare to send, before the audio loop starts.
 *
 * @return 0, -ENOMEM.
 */
int dtmfKeys_start(void);

/**
 * Source for audioLoop_startSource(): the digits, then half a second of
 * silence in which more may be typed.
 *
 * @param samples: filled with audio at 8 kHz.
 * @param count: number of samples.
 * @return false after the end.
 */
bool dtmfKeys_samples(int16_t *samples, size_t count);

/**
 * @return true while a digit waits or sounds.
 */
bool dtmfKeys_sending(void);

/**
 * Drop the digits and free what dtmfKeys_start() took, once the audio loop
 * stopped.
 */
void dtmfKeys_stop(void);

#ifdef __cplusplus
}
#endif

#endif // DTMF_KEYS_H

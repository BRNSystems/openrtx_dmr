/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VOICE_LEVEL_H
#define VOICE_LEVEL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Level of decoded DMR voices (docs/specs/dmr-voice-level.md): a fixed gain,
 * or one that follows the talker. Pure arithmetic, no memory of its own.
 */

/**
 * Setting dmr_voice_level.
 */
enum voiceLevelMode {
    VOICE_LEVEL_AS_SENT = 0, ///< Samples are left as decoded.
    VOICE_LEVEL_AUTO,        ///< The gain follows the talker.
    VOICE_LEVEL_M6DB,        ///< -6 dB.
    VOICE_LEVEL_P6DB,        ///< +6 dB.
    VOICE_LEVEL_P12DB,       ///< +12 dB.
    VOICE_LEVEL_NUM,         ///< Number of choices, not a choice.
};

/**
 * State of one call.
 */
struct voiceLevel {
    uint16_t gain; ///< Gain at the end of the last frame, 1/256.
};

/**
 * Begin a call, at the gain 1.
 *
 * @param v: its state.
 */
void voiceLevel_reset(struct voiceLevel *v);

/**
 * Set the level of a frame, in place.
 *
 * @param v: state of the call.
 * @param mode: enum voiceLevelMode.
 * @param samples: the frame, 20 ms.
 * @param count: samples in it.
 */
void voiceLevel_apply(struct voiceLevel *v, uint8_t mode, int16_t *samples,
                      size_t count);

#ifdef __cplusplus
}
#endif

#endif // VOICE_LEVEL_H

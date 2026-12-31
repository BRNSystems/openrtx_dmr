/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VOCODER_H
#define VOCODER_H

#include "interfaces/dmr.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A vocoder carried in DMR voice frames, as the DMR codec thread
 * (core/dmr_codec.h) drives it: each frame holds 20 ms of speech, 160 samples
 * at 8 kHz, in DMR_VOICE_FRAME_BYTES. Implemented by AMBE+2 (core/ambe.h) for
 * DMR and by Codec2 (core/codec2_dmr.h) for DMR2.
 *
 * Encoding and decoding never run at the same time, so an implementation may
 * keep a single state for both.
 *
 * init() and terminate() run on the rtx thread, whose stack is only
 * RTX_THREAD_STKSIZE bytes; reset(), encode() and decode() run on the codec
 * thread, with the stack of stackSize. Work that needs a large stack, such as
 * codec2_create(), belongs in reset().
 */

#define VOCODER_FRAME_SAMPLES 160 ///< Samples of one frame, at 8 kHz.

/**
 * Vocoder operations.
 */
struct vocoder_ops {
    int (*init)(void);       ///< Allocate the state: 0, or a negative errno.
    void (*reset)(void);     ///< Fresh state, at each call and transmission.
    void (*terminate)(void); ///< Release the state.
    void (*encode)(int16_t *pcm, uint8_t *frame); ///< pcm may be modified.
    void (*decode)(const uint8_t *frame, int16_t *pcm);
    size_t stackSize; ///< Of the codec thread, 0: CODEC2_THREAD_STKSIZE.
};

#ifdef __cplusplus
}
#endif

#endif // VOCODER_H

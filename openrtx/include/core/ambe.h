/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AMBE_H
#define AMBE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * AMBE+2 vocoder, as used by DMR: one frame carries 20 ms of speech, 160
 * samples at 8 kHz, in 72 bits (49 voice bits plus FEC).
 *
 * The implementation is platform specific and replaceable: the current one
 * calls into a vendor codec image placed in flash at build time.
 */

#define AMBE_FRAME_BYTES   9    ///< Size of one encoded frame, FEC included.
#define AMBE_FRAME_SAMPLES 160  ///< Samples of one decoded frame, at 8 kHz.

/**
 * Allocate the vocoder state and initialise it.
 *
 * @return 0 on success, -ENOENT if no codec is present in the firmware image,
 * -ENOMEM if the state cannot be allocated.
 */
int ambe_init(void);

/**
 * Reset the encoder and decoder state, at the start of a call or of a
 * transmission.
 */
void ambe_reset(void);

/**
 * Release the vocoder state.
 */
void ambe_terminate(void);

/**
 * Decode one frame.
 *
 * @param frame: AMBE_FRAME_BYTES of encoded speech, FEC included.
 * @param pcm: AMBE_FRAME_SAMPLES output samples.
 */
void ambe_decode(const uint8_t *frame, int16_t *pcm);

/**
 * Encode one frame.
 *
 * @param pcm: AMBE_FRAME_SAMPLES input samples, may be modified.
 * @param frame: AMBE_FRAME_BYTES of encoded speech, FEC included.
 */
void ambe_encode(int16_t *pcm, uint8_t *frame);

#ifdef __cplusplus
}
#endif

#endif // AMBE_H

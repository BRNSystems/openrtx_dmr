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
 * The implementation is platform specific: on the MD-UV3x0 it is free
 * software, lib/openambe glued by platform/drivers/audio/ambe_open.cpp.
 */

#define AMBE_FRAME_BYTES 9     ///< Size of one encoded frame, FEC included.
#define AMBE_FRAME_SAMPLES 160 ///< Samples of one decoded frame, at 8 kHz.

/**
 * Allocate the vocoder state and initialise it.
 *
 * @return 0 on success, -ENOMEM if the state cannot be allocated.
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

#ifdef ENABLE_STDIO
/**
 * Debug builds: print the encode and decode times since the last call, and
 * clear them. May block on the USB serial port: call it from a thread with
 * nothing time critical to do.
 */
void ambe_printStats(void);
#endif

#ifdef __cplusplus
}
#endif

#endif // AMBE_H

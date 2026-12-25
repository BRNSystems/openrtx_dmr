/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REC_CAPTURE_H
#define REC_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/audio_path.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Audio capture of the voice recorder for its WAV formats
 * (docs/specs/voice-recorder.md): a thread reads an input path in 20 ms
 * blocks, filtered as the Codec2 encoder filters them, and hands each as
 * frames of REC_FRAME_SAMPLES samples of 16-bit PCM or mu-law, or as the
 * IMA ADPCM blocks completed. It never touches the file system.
 */

/**
 * Called from the capture thread with each frame.
 *
 * @param frame: the frame, REC_FRAME_SAMPLES samples at the rate asked,
 * or an ADPCM block of IMA_ADPCM_BLOCK_SAMPLES.
 * @param len: its bytes.
 */
typedef void (*recCaptureFn)(const uint8_t *frame, size_t len);

/**
 * Start capturing.
 *
 * @param path: an open input path to the MCU.
 * @param format: REC_FORMAT_PCM, REC_FORMAT_ULAW or REC_FORMAT_ADPCM; the
 * ADPCM encoder is on the heap while the capture runs.
 * @param rate: sample rate, 8000 or 16000 Hz; a block of 20 ms gives
 * 1 or 2 frames.
 * @param fn: called with each frame.
 * @return 0, -EINVAL for another format or rate, -EBUSY if running,
 * -ENOMEM.
 */
int recCapture_start(const pathId path, const uint8_t format,
                     const uint32_t rate, recCaptureFn fn);

/**
 * Stop capturing and wait for the thread.
 */
void recCapture_stop(void);

/**
 * @return true while the thread runs; it ends by itself when its path
 * closes.
 */
bool recCapture_running(void);

/**
 * @return the loudest sample of the last frame, 0 - 32767, for a level
 * meter.
 */
uint16_t recCapture_peak(void);

#ifdef __cplusplus
}
#endif

#endif // REC_CAPTURE_H

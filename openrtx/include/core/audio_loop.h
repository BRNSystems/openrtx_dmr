/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_LOOP_H
#define AUDIO_LOOP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/audio_path.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Audio through the MCU: a thread reads an input path in 20 ms blocks of
 * 8 kHz samples, filtered as the Codec2 encoder filters them (DC block,
 * gain, decimation), hands each block to a tap and, with an output path,
 * writes it there at 48 kHz. The FM OpMode uses it for TX through the MCU,
 * the voice recorder for its WAV capture (core/rec_capture.h). Without an
 * input, it writes the blocks of a source instead (a recording sent).
 */

#define AUDIO_LOOP_SAMPLES 160 ///< Samples of a block, 20 ms at 8 kHz.

/**
 * Called from the loop thread with each block.
 *
 * @param samples: AUDIO_LOOP_SAMPLES samples at 8 kHz.
 * @param count: their number.
 */
typedef void (*audioLoopTap)(const int16_t *samples, size_t count);

/**
 * Called from the loop thread for each block to write out.
 *
 * @param samples: filled with AUDIO_LOOP_SAMPLES samples at 8 kHz.
 * @param count: their number.
 * @return false when there is no more: the loop ends.
 */
typedef bool (*audioLoopSource)(int16_t *samples, size_t count);

/**
 * Start the loop.
 *
 * @param in: an open input path to the MCU.
 * @param out: an open output path from the MCU, or a negative value for
 * none.
 * @param tap: called with each block, or NULL.
 * @return 0, -EBUSY if running, -ENOMEM.
 */
int audioLoop_start(const pathId in, const pathId out, audioLoopTap tap);

/**
 * Start the loop without an input: the source's blocks to the output.
 *
 * @param out: an open output path from the MCU.
 * @param source: gives each block.
 * @return 0, -EBUSY if running, -ENOMEM.
 */
int audioLoop_startSource(const pathId out, audioLoopSource source);

/**
 * Stop the loop and wait for its thread.
 */
void audioLoop_stop(void);

/**
 * @return true while the thread runs; it ends by itself when a path
 * closes.
 */
bool audioLoop_running(void);

/**
 * @return the loudest sample of the last block, 0 - 32767, for a level
 * meter.
 */
uint16_t audioLoop_peak(void);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_LOOP_H

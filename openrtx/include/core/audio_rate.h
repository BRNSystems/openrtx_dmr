/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_RATE_H
#define AUDIO_RATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Sample rates of the audio loop (core/audio_loop.h), docs/specs/
 * audio-rate.md: the conversions from the rate of the input stream to the
 * rate of the loop, and from the rate of the loop to the rate of the
 * output stream. Pure functions, no hardware.
 */

#define AUDIO_RATE_HZ_8K 8000       ///< Loop rate of the voice band.
#define AUDIO_RATE_HZ_16K 16000     ///< Loop rate of the wider band.
#define AUDIO_BLOCK_MS 20           ///< Length of a loop block.
#define AUDIO_BLOCK_SAMPLES_MAX 320 ///< Samples of a block at 16 kHz.
#define AUDIO_OUT_HZ 48000          ///< Rate of the output stream.
#define AUDIO_SPK_HZ 8000           ///< Rate of a speaker output stream.

/**
 * @param hz: a sample rate.
 * @return true for a rate the loop runs at: 8 or 16 kHz.
 */
bool audioRate_supported(uint32_t hz);

/**
 * The rate of an audio_rate setting: 16 kHz only where the speaker plays
 * it (CONFIG_SPEAKER_RATE_MAX), so a value saved elsewhere gives 8 kHz.
 *
 * @param setting: enum audioRate.
 * @return the rate in Hz.
 */
uint32_t audioRate_hzOf(uint8_t setting);

/**
 * @param hz: a loop rate, 8 or 16 kHz.
 * @return the samples of a 20 ms block at that rate.
 */
size_t audioRate_block(uint32_t hz);

/**
 * @param hz: a loop rate, 8 or 16 kHz.
 * @param oversample: input samples per 8 kHz sample, CONFIG_MIC_OVERSAMPLE.
 * @return the sample rate of the input stream that gives hz after
 * decimation: 8 kHz * oversample, 16 kHz * oversample / 2 (at least 16 kHz).
 */
uint32_t audioRate_inputHz(uint32_t hz, uint8_t oversample);

/**
 * The decimator of the input stream to the loop rate. At 8 kHz the average
 * of the samples of each period; at 16 kHz two averages one after the
 * other, a triangular window that falls off faster above the new Nyquist
 * frequency (core/fir.hpp).
 */
struct audioDecimator;

/**
 * @param hz: the loop rate, 8 or 16 kHz.
 * @param oversample: input samples per 8 kHz sample.
 * @return the decimator, NULL when the heap is full; free it with
 * audioDecimator_destroy().
 */
struct audioDecimator *audioDecimator_create(uint32_t hz, uint8_t oversample);

/**
 * A decimator by a ratio, for audio that is already a sample stream: a
 * 16 kHz recording sent at 8 kHz is ratio 2, triangular.
 *
 * @param ratio: input samples per output one.
 * @param triangle: the triangular window (ratio up to 4), else the average.
 * @return the decimator, NULL when the heap is full.
 */
struct audioDecimator *audioDecimator_createRatio(const uint8_t ratio,
                                                  const bool triangle);

/**
 * @param d: a decimator, or NULL.
 */
void audioDecimator_destroy(struct audioDecimator *d);

/**
 * One input sample in.
 *
 * @param d: the decimator.
 * @param sample: the input sample, the output one when true is returned.
 * @return true when an output sample is ready.
 */
bool audioDecimator_step(struct audioDecimator *d, int16_t *sample);

/**
 * Raise a block to the output rate by straight lines between the samples,
 * so the output carries no images of the voice band.
 *
 * @param prev: the last sample of the block before, 0 at the start.
 * @param in: count samples at the loop rate.
 * @param count: their number.
 * @param steps: output samples per input one, AUDIO_OUT_HZ / loop rate.
 * @param out: count * steps samples.
 * @return the last input sample, the prev of the next block.
 */
int16_t audioRate_interpolate(int16_t prev, const int16_t *in, size_t count,
                              uint8_t steps, int16_t *out);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_RATE_H

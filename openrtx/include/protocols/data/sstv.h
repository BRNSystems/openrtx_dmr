/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_H
#define SSTV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSTV_WIDTH 320U  ///< Martin M1 picture width.
#define SSTV_HEIGHT 256U ///< Martin M1 picture lines.
#define SSTV_MAX_SOURCE_WIDTH 320U
#define SSTV_MAX_SOURCE_HEIGHT 256U

/** Transmit modes. */
enum sstv_mode {
    SSTV_MODE_MARTIN_M1 = 0, ///< Martin M1, RGB, 256 lines, 114 s.
    SSTV_MODE_ROBOT_36,      ///< Robot 36 colour, 240 lines, 36 s.
    SSTV_MODE_ROBOT_72,      ///< Robot 72 colour, 240 lines, 72 s.
    SSTV_MODES,              ///< Number of modes, not a mode.
};

struct sstv_timing;

/**
 * Source image reader: return the colour of pixel (x, y) as 0xRRGGBB.
 * Called once per output sample, so the image may change while encoding.
 */
typedef uint32_t (*sstv_pixel_fn)(void *ctx, uint16_t x, uint16_t y);

struct sstv_encoder {
    const struct sstv_timing *timing; ///< Mode being sent.
    sstv_pixel_fn read_pixel;
    void *ctx;
    uint8_t *chroma; ///< Robot 36 even-line R-Y and B-Y, or NULL.
    uint32_t sample_rate;
    uint32_t phase;
    uint32_t phase_step;
    uint32_t segment_samples;
    uint32_t segment_sample;
    uint32_t elapsed_us;      ///< Nominal time at the end of the segment.
    uint32_t elapsed_samples; ///< Samples up to the end of the segment.
    uint16_t source_width;
    uint16_t source_height;
    uint16_t line;
    uint16_t cached_pixel; ///< Last even-line pixel cached for Robot 36.
    uint8_t header_segment;
    uint8_t line_segment;
    bool active;
};

/**
 * Initialize a streaming encoder. The source image is scaled to 320 pixels
 * by the mode's lines by pixel repetition and read through read_pixel while
 * encoding, in increasing row order (a row may be read many times).
 * Robot 36 allocates a 640-byte chroma cache. Call sstv_encoder_terminate()
 * after every successful initialization, including when a send is cancelled,
 * before initializing the encoder again.
 *
 * @param encoder: encoder to initialize.
 * @param mode: transmit mode.
 * @param read_pixel: source image reader.
 * @param ctx: opaque pointer passed to read_pixel.
 * @param image_width: source width, at most SSTV_MAX_SOURCE_WIDTH.
 * @param image_height: source height, at most SSTV_MAX_SOURCE_HEIGHT.
 * @param sample_rate: output sample rate in Hz.
 * @return true on success, false on invalid parameters or allocation failure.
 */
bool sstv_encoder_init_mode(struct sstv_encoder *encoder, enum sstv_mode mode,
                            sstv_pixel_fn read_pixel, void *ctx,
                            uint16_t image_width, uint16_t image_height,
                            uint32_t sample_rate);

/**
 * Initialize a streaming Martin M1 encoder, as sstv_encoder_init_mode().
 *
 * @param encoder: encoder to initialize.
 * @param read_pixel: source image reader.
 * @param ctx: opaque pointer passed to read_pixel.
 * @param image_width: source width, at most SSTV_MAX_SOURCE_WIDTH.
 * @param image_height: source height, at most SSTV_MAX_SOURCE_HEIGHT.
 * @param sample_rate: output sample rate in Hz.
 * @return true on success, false on invalid parameters.
 */
bool sstv_encoder_init(struct sstv_encoder *encoder, sstv_pixel_fn read_pixel,
                       void *ctx, uint16_t image_width, uint16_t image_height,
                       uint32_t sample_rate);

/**
 * Release resources from a successfully initialized encoder and stop it.
 * The encoder may also be zero-initialized before this call.
 *
 * @param encoder: encoder to terminate.
 */
void sstv_encoder_terminate(struct sstv_encoder *encoder);

/** Generate up to sample_capacity mono PCM samples; returns samples written. */
size_t sstv_encoder_generate(struct sstv_encoder *encoder, int16_t *samples,
                             size_t sample_capacity);

/** Return true until all image lines of the mode have been emitted. */
bool sstv_encoder_active(const struct sstv_encoder *encoder);

/**
 * @param mode: a transmit mode, below SSTV_MODES.
 * @return its short name, as the receiver shows it ("M1", "R36", "R72").
 */
const char *sstv_mode_name(enum sstv_mode mode);

#ifdef __cplusplus
}
#endif

#endif // SSTV_H
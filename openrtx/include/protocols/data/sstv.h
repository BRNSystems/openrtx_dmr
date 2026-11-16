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

#define SSTV_WIDTH 320U
#define SSTV_HEIGHT 256U
#define SSTV_MAX_SOURCE_WIDTH 320U
#define SSTV_MAX_SOURCE_HEIGHT 256U

/**
 * Source image reader: return the colour of pixel (x, y) as 0xRRGGBB.
 * Called once per output sample, so the image may change while encoding.
 */
typedef uint32_t (*sstv_pixel_fn)(void *ctx, uint16_t x, uint16_t y);

struct sstv_encoder {
    sstv_pixel_fn read_pixel;
    void *ctx;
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
    uint8_t header_segment;
    uint8_t line_segment;
    bool active;
};

/**
 * Initialize a streaming Martin M1 encoder. The source image is scaled to
 * 320x256 by pixel repetition and read through read_pixel while encoding.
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

/** Generate up to sample_capacity mono PCM samples; returns samples written. */
size_t sstv_encoder_generate(struct sstv_encoder *encoder, int16_t *samples,
                             size_t sample_capacity);

/** Return true until all 256 Martin M1 image lines have been emitted. */
bool sstv_encoder_active(const struct sstv_encoder *encoder);

#ifdef __cplusplus
}
#endif

#endif // SSTV_H
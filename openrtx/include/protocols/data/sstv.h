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
#define SSTV_RGB_CHANNELS 3U
#define SSTV_MAX_SOURCE_WIDTH 320U
#define SSTV_MAX_SOURCE_HEIGHT 256U

struct sstv_encoder
{
    const uint8_t *image;
    uint32_t sample_rate;
    uint32_t phase;
    uint32_t phase_step;
    uint32_t segment_samples;
    uint32_t segment_sample;
    uint16_t source_width;
    uint16_t source_height;
    uint16_t line;
    uint8_t header_segment;
    uint8_t line_segment;
    bool active;
};

/** Initialize a streaming Martin M1 encoder from an RGB image. */
bool sstv_encoder_init(struct sstv_encoder *encoder, const uint8_t *image,
                       uint16_t image_width, uint16_t image_height,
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
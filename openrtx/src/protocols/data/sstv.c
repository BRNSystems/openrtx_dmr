/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/sstv.h"

#include <math.h>
#include <string.h>

#define SSTV_VIS_CODE 44U
#define SSTV_HEADER_SEGMENTS 13U
#define SSTV_SYNC_US 4862U
#define SSTV_PORCH_US 572U
#define SSTV_COLOR_US 146432U
#define SSTV_AMPLITUDE 12000.0f

enum sstv_line_segment
{
    SSTV_LINE_SYNC = 0,
    SSTV_LINE_PORCH_1,
    SSTV_LINE_GREEN,
    SSTV_LINE_PORCH_2,
    SSTV_LINE_BLUE,
    SSTV_LINE_PORCH_3,
    SSTV_LINE_RED,
    SSTV_LINE_PORCH_4,
};

static uint32_t samples_for_us(const uint32_t duration_us,
                               const uint32_t sample_rate)
{
    return (uint32_t)(((uint64_t)duration_us * sample_rate + 500000U) /
                      1000000U);
}

/*
 * Segment boundaries are placed on an absolute timeline, so that rounding each
 * segment to whole samples does not accumulate into a line-length error, which
 * the receiver would show as a slanted image.
 */
static void set_tone(struct sstv_encoder *encoder, const uint16_t frequency,
                     const uint32_t duration_us)
{
    encoder->phase_step =
        (uint32_t)(4294967296.0 * frequency / encoder->sample_rate);
    encoder->elapsed_us += duration_us;
    const uint32_t end = samples_for_us(encoder->elapsed_us,
                                        encoder->sample_rate);
    encoder->segment_samples = end - encoder->elapsed_samples;
    encoder->elapsed_samples = end;
    encoder->segment_sample = 0U;
}

static void set_header_segment(struct sstv_encoder *encoder)
{
    uint16_t frequency = 0U;
    uint32_t duration_us = 30000U;

    switch (encoder->header_segment) {
        case 0U:
        case 2U:
            frequency = 1900U;
            duration_us = 300000U;
            break;
        case 1U:
            frequency = 1200U;
            duration_us = 10000U;
            break;
        case 3U:
        case 12U:
            frequency = 1200U;
            break;
        default: {
            const uint8_t bit = encoder->header_segment - 4U;
            bool visBit = false;
            if (bit < 7U) {
                visBit = (SSTV_VIS_CODE & (1U << bit)) != 0U;
            } else {
                uint8_t oneCount = 0U;
                for (uint8_t i = 0U; i < 7U; i++)
                    oneCount += (SSTV_VIS_CODE >> i) & 1U;
                visBit = (oneCount & 1U) != 0U;
            }
            frequency = visBit ? 1100U : 1300U;
            break;
        }
    }

    set_tone(encoder, frequency, duration_us);
}

static void set_line_segment(struct sstv_encoder *encoder)
{
    switch (encoder->line_segment) {
        case SSTV_LINE_SYNC:
            set_tone(encoder, 1200U, SSTV_SYNC_US);
            break;
        case SSTV_LINE_PORCH_1:
        case SSTV_LINE_PORCH_2:
        case SSTV_LINE_PORCH_3:
        case SSTV_LINE_PORCH_4:
            set_tone(encoder, 1500U, SSTV_PORCH_US);
            break;
        case SSTV_LINE_GREEN:
        case SSTV_LINE_BLUE:
        case SSTV_LINE_RED:
            set_tone(encoder, 1500U, SSTV_COLOR_US);
            break;
        default:
            encoder->active = false;
            break;
    }
}

bool sstv_encoder_init(struct sstv_encoder *encoder, sstv_pixel_fn read_pixel,
                       void *ctx, const uint16_t image_width,
                       const uint16_t image_height,
                       const uint32_t sample_rate)
{
    if ((encoder == NULL) || (read_pixel == NULL) || (image_width == 0U) ||
        (image_width > SSTV_MAX_SOURCE_WIDTH) || (image_height == 0U) ||
        (image_height > SSTV_MAX_SOURCE_HEIGHT) || (sample_rate < 8000U) ||
        (sample_rate > 96000U))
        return false;

    memset(encoder, 0, sizeof(*encoder));
    encoder->read_pixel = read_pixel;
    encoder->ctx = ctx;
    encoder->sample_rate = sample_rate;
    encoder->source_width = image_width;
    encoder->source_height = image_height;
    encoder->active = true;
    set_header_segment(encoder);
    return true;
}

static uint16_t pixel_frequency(const struct sstv_encoder *encoder)
{
    // Martin M1 scans green, blue, red; shifts select them from 0xRRGGBB
    static const uint8_t COMPONENT_SHIFT[] = {8U, 0U, 16U};
    const uint32_t pixel =
        (uint32_t)((uint64_t)encoder->segment_sample * SSTV_WIDTH /
                   encoder->segment_samples);
    const uint16_t source_x = pixel * encoder->source_width / SSTV_WIDTH;
    const uint16_t source_y =
        (uint32_t)encoder->line * encoder->source_height / SSTV_HEIGHT;
    const uint8_t shift = COMPONENT_SHIFT[(encoder->line_segment - 2U) / 2U];
    const uint32_t rgb = encoder->read_pixel(encoder->ctx, source_x, source_y);
    const uint8_t value = (uint8_t)(rgb >> shift);

    return (uint16_t)(1500U + (uint32_t)value * 800U / 255U);
}

static void advance_segment(struct sstv_encoder *encoder)
{
    if (encoder->header_segment < SSTV_HEADER_SEGMENTS) {
        encoder->header_segment++;
        if (encoder->header_segment < SSTV_HEADER_SEGMENTS) {
            set_header_segment(encoder);
            return;
        }
        encoder->line = 0U;
        encoder->line_segment = SSTV_LINE_SYNC;
        set_line_segment(encoder);
        return;
    }

    encoder->line_segment++;
    if (encoder->line_segment > SSTV_LINE_PORCH_4) {
        encoder->line_segment = SSTV_LINE_SYNC;
        encoder->line++;
        if (encoder->line >= SSTV_HEIGHT) {
            encoder->active = false;
            return;
        }
    }
    set_line_segment(encoder);
}

size_t sstv_encoder_generate(struct sstv_encoder *encoder, int16_t *samples,
                             const size_t sample_capacity)
{
    if ((encoder == NULL) || (samples == NULL) || !encoder->active)
        return 0U;

    size_t produced = 0U;
    while ((produced < sample_capacity) && encoder->active) {
        if ((encoder->header_segment >= SSTV_HEADER_SEGMENTS) &&
            ((encoder->line_segment == SSTV_LINE_GREEN) ||
             (encoder->line_segment == SSTV_LINE_BLUE) ||
             (encoder->line_segment == SSTV_LINE_RED))) {
            const uint16_t frequency = pixel_frequency(encoder);
            encoder->phase_step =
                (uint32_t)(4294967296.0 * frequency / encoder->sample_rate);
        }

        const float phase = (float)((double)encoder->phase *
                                    (2.0 * 3.14159265358979323846 /
                                     4294967296.0));
        samples[produced++] = (int16_t)(SSTV_AMPLITUDE * sinf(phase));
        encoder->phase += encoder->phase_step;
        encoder->segment_sample++;
        if (encoder->segment_sample >= encoder->segment_samples)
            advance_segment(encoder);
    }

    return produced;
}

bool sstv_encoder_active(const struct sstv_encoder *encoder)
{
    return (encoder != NULL) && encoder->active;
}
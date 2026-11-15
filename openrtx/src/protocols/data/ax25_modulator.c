/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ax25.h"

#include <math.h>
#include <string.h>

#define AX25_PI 3.14159265358979323846
#define AX25_MARK_HZ 1200U
#define AX25_SPACE_HZ 2200U
#define AX25_BAUD 1200U

bool ax25_modulator_init(struct ax25_modulator *modulator,
                         const uint8_t *frame, const size_t frame_capacity,
                         const size_t bit_count, const uint32_t sample_rate,
                         const uint16_t amplitude)
{
    if ((modulator == NULL) || (frame == NULL) || (bit_count == 0U) ||
        (frame_capacity > SIZE_MAX / 8U) ||
        (bit_count > frame_capacity * 8U) || (sample_rate < 8000U) ||
        ((uint32_t)AX25_BAUD >= sample_rate) ||
        (AX25_SPACE_HZ >= sample_rate / 2U) || (amplitude == 0U) ||
        (amplitude > 32767U))
        return false;

    memset(modulator, 0, sizeof(*modulator));
    modulator->frame = frame;
    modulator->bit_count = bit_count;
    modulator->sample_rate = sample_rate;
    modulator->baud = AX25_BAUD;
    modulator->amplitude = amplitude;
    modulator->mark = ((frame[0] & 1U) != 0U);
    modulator->mark_phase_step =
        (uint32_t)(4294967296.0 * AX25_MARK_HZ / sample_rate);
    modulator->space_phase_step =
        (uint32_t)(4294967296.0 * AX25_SPACE_HZ / sample_rate);
    modulator->phase_step = modulator->mark_phase_step;
    return true;
}

size_t ax25_modulator_generate(struct ax25_modulator *modulator,
                               int16_t *output, const size_t capacity)
{
    if ((modulator == NULL) || (output == NULL))
        return 0U;

    size_t generated = 0U;
    while ((generated < capacity) &&
           (modulator->bit_position < modulator->bit_count)) {
        modulator->phase_step = modulator->mark
                                    ? modulator->mark_phase_step
                                    : modulator->space_phase_step;
        const float sample = (float)modulator->amplitude *
                             sinf((float)((double)modulator->phase *
                                          (2.0 * AX25_PI / 4294967296.0)));
        output[generated++] = (int16_t)sample;
        modulator->phase += modulator->phase_step;

        modulator->sample_phase += modulator->baud;
        if (modulator->sample_phase >= modulator->sample_rate) {
            modulator->sample_phase -= modulator->sample_rate;
            modulator->bit_position++;
            if (modulator->bit_position < modulator->bit_count) {
                const size_t position = modulator->bit_position;
                const bool bit = ((modulator->frame[position >> 3] >>
                                   (position & 7U)) & 1U) != 0U;
                if (!bit)
                    modulator->mark = !modulator->mark;
            }
        }
    }

    return generated;
}

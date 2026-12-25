/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/pocsag_modulator.h"

#include <string.h>

bool pocsag_modulator_init(struct pocsag_modulator *modulator,
                           const uint8_t *frame, const size_t frame_size,
                           const uint32_t sample_rate, const uint16_t baud,
                           const int16_t amplitude, const bool inverted)
{
    if ((modulator == NULL) || (frame == NULL) || (frame_size == 0U)
        || (frame_size > SIZE_MAX / 8U) || (sample_rate == 0U)
        || ((baud != 512U) && (baud != 1200U) && (baud != 2400U))
        || ((uint32_t)baud >= sample_rate) || (amplitude <= 0))
        return false;

    memset(modulator, 0, sizeof(*modulator));
    modulator->frame = frame;
    modulator->bit_count = frame_size * 8U;
    modulator->sample_rate = sample_rate;
    modulator->baud = baud;
    modulator->amplitude = amplitude;
    modulator->inverted = inverted;
    return true;
}

void pocsag_modulator_set_compensation(struct pocsag_modulator *modulator,
                                       const uint16_t gain_q8,
                                       const uint32_t time_constant_us)
{
    modulator->comp_gain = gain_q8;
    modulator->comp_lowpass = 0;

    /*
     * 1 - exp(-1/n) with n samples per time constant, approximated by
     * 1 / (n + 0.5), within 0.1% for n above 10.
     */
    const uint64_t n_x1e6 = (uint64_t)time_constant_us * modulator->sample_rate;
    uint64_t beta = (65536ULL * 1000000ULL) / (n_x1e6 + 500000ULL);
    modulator->comp_beta = (beta > 65535U) ? 65535U : (uint16_t)beta;
}

/*
 * Apply the transmitter pre-compensation to one baseband sample.
 */
static int16_t compensate(struct pocsag_modulator *modulator,
                          const int16_t sample)
{
    if (modulator->comp_gain == 0U)
        return sample;

    int64_t error = ((int64_t)sample * 256) - modulator->comp_lowpass;
    modulator->comp_lowpass += (int32_t)((error * modulator->comp_beta) >> 16);

    int32_t highpass = sample - (modulator->comp_lowpass / 256);
    int32_t out = sample + ((highpass * (int32_t)modulator->comp_gain) / 256);

    if (out > INT16_MAX)
        out = INT16_MAX;
    if (out < INT16_MIN)
        out = INT16_MIN;

    return (int16_t)out;
}

size_t pocsag_modulator_generate(struct pocsag_modulator *modulator,
                                 int16_t *output, const size_t capacity)
{
    if ((modulator == NULL) || (output == NULL))
        return 0U;

    size_t generated = 0U;
    while ((generated < capacity)
           && (modulator->bit_position < modulator->bit_count)) {
        const size_t bit_position = modulator->bit_position;
        const uint8_t bit = (uint8_t)((modulator->frame[bit_position >> 3]
                                       >> (7U - (bit_position & 7U)))
                                      & 1U);
        const bool lower_frequency = (bit != 0U) != modulator->inverted;

        const int16_t sample = lower_frequency ?
                                   (int16_t)-modulator->amplitude :
                                   modulator->amplitude;
        output[generated++] = compensate(modulator, sample);

        modulator->sample_phase += modulator->baud;
        if (modulator->sample_phase >= modulator->sample_rate) {
            modulator->sample_phase -= modulator->sample_rate;
            modulator->bit_position++;
        }
    }

    return generated;
}

bool pocsag_demodulator_init(struct pocsag_demodulator *demodulator,
                             const uint32_t sample_rate, const uint16_t baud)
{
    if ((demodulator == NULL) || (sample_rate == 0U)
        || ((baud != 512U) && (baud != 1200U) && (baud != 2400U))
        || ((uint32_t)baud >= sample_rate))
        return false;

    memset(demodulator, 0, sizeof(*demodulator));
    demodulator->sample_rate = sample_rate;
    demodulator->baud = baud;
    return true;
}

static void capture_bit(struct pocsag_demodulator *demodulator,
                        const bool received_bit)
{
    if (!demodulator->capturing) {
        demodulator->sync_shift = (demodulator->sync_shift << 1)
                                | (received_bit ? 1U : 0U);
        if (demodulator->sync_bits < 32U)
            demodulator->sync_bits++;

        if (demodulator->sync_bits == 32U) {
            const int sync = pocsag_checkSync(demodulator->sync_shift);
            if (sync != 0) {
                demodulator->inverted = sync < 0;
                demodulator->frame[0] = (uint8_t)(demodulator->sync_shift
                                                  >> 24);
                demodulator->frame[1] = (uint8_t)(demodulator->sync_shift
                                                  >> 16);
                demodulator->frame[2] = (uint8_t)(demodulator->sync_shift >> 8);
                demodulator->frame[3] = (uint8_t)demodulator->sync_shift;
                demodulator->capture_bits = 32U;
                demodulator->capturing = true;
            }
        }
        return;
    }

    if (received_bit)
        ((uint8_t *)demodulator->frame)[demodulator->capture_bits >> 3] |=
            (uint8_t)(1U << (7U - (demodulator->capture_bits & 7U)));

    demodulator->capture_bits++;
}

bool pocsag_demodulator_process(struct pocsag_demodulator *demodulator,
                                const int16_t *samples,
                                const size_t sample_count,
                                struct pocsag_address *sender, char *message,
                                const size_t message_capacity)
{
    if ((demodulator == NULL) || (samples == NULL) || (message == NULL)
        || (message_capacity == 0U))
        return false;

    const uint32_t frame_bits =
        (uint32_t)(POCSAG_BATCH_COUNT * POCSAG_BATCH_BYTES * 8U);

    for (size_t sample = 0; sample < sample_count; sample++) {
        const bool level = samples[sample] < 0;

        if (demodulator->timing_locked
            && (level != demodulator->previous_level))
            demodulator->bit_phase = demodulator->sample_rate / 2U;

        demodulator->previous_level = level;
        if (!demodulator->timing_locked) {
            if (level != demodulator->level) {
                demodulator->timing_locked = true;
                demodulator->bit_phase = demodulator->sample_rate / 2U;
                demodulator->previous_level = level;
            }
            demodulator->level = level;
            continue;
        }

        demodulator->bit_phase += demodulator->baud;
        if (demodulator->bit_phase >= demodulator->sample_rate) {
            demodulator->bit_phase -= demodulator->sample_rate;
            capture_bit(demodulator, level);

            if (demodulator->capturing
                && (demodulator->capture_bits >= frame_bits)) {
                const bool decoded =
                    pocsag_decode((const uint8_t *)demodulator->frame,
                                  sizeof(demodulator->frame), POCSAG_ANY_RIC,
                                  sender, message, message_capacity);
                demodulator->capturing = false;
                demodulator->capture_bits = 0U;
                demodulator->sync_bits = 0U;
                demodulator->sync_shift = 0U;
                demodulator->timing_locked = false;
                if (decoded)
                    return true;
            }
        }

        demodulator->level = level;
    }

    return false;
}
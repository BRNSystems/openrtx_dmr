/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/pocsag_modulator.h"

#include <stdlib.h>
#include <string.h>

bool pocsag_modulator_init(struct pocsag_modulator *modulator,
                           const uint8_t *frame, const size_t frame_size,
                           const uint32_t sample_rate, const uint16_t baud,
                           const int16_t amplitude, const bool inverted)
{
    if ((modulator == NULL) || (frame == NULL) || (frame_size == 0U)
        || (frame_size > SIZE_MAX / 8U) || (sample_rate == 0U)
        || ((baud != 512U) && (baud != 1200U) && (baud != 2400U)
            && (baud != 4800U))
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

void pocsag_modulator_setSlope(struct pocsag_modulator *modulator,
                               const uint8_t samples)
{
    modulator->slew = (int16_t)((2 * modulator->amplitude) / samples);
}

/*
 * The next sample on the way to a level, with the slope limited.
 */
static int16_t follow(struct pocsag_modulator *modulator, const int16_t level)
{
    const int32_t step = (int32_t)level - modulator->level;

    if ((modulator->slew == 0) || (abs(step) <= modulator->slew))
        modulator->level = level;
    else
        modulator->level += (step > 0) ? modulator->slew : -modulator->slew;

    return modulator->level;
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
        output[generated++] = compensate(modulator,
                                         follow(modulator, sample));

        modulator->sample_phase += modulator->baud;
        if (modulator->sample_phase >= modulator->sample_rate) {
            modulator->sample_phase -= modulator->sample_rate;
            modulator->bit_position++;
        }
    }

    return generated;
}

/// Bits the threshold averages over while waiting for a sync codeword.
#define POCSAG_RX_FAST_BITS 8U
/// Bits the threshold averages over during a frame (BCH words are balanced).
#define POCSAG_RX_SLOW_BITS 64U
/// The low-pass averages over this fraction of a bit (1/4).
#define POCSAG_RX_SMOOTH_DIV 4U

/*
 * Largest n with 2^n <= value, at least 0.
 */
static uint8_t log2_floor(uint32_t value)
{
    uint8_t n = 0;

    while (value > 1U) {
        value >>= 1;
        n++;
    }

    return n;
}

bool pocsag_demodulator_init(struct pocsag_demodulator *demodulator,
                             const uint32_t sample_rate, const uint16_t baud)
{
    if ((demodulator == NULL) || (sample_rate == 0U)
        || ((baud != 512U) && (baud != 1200U) && (baud != 2400U))
        || ((uint32_t)baud >= sample_rate))
        return false;

    const uint32_t samples_per_bit = sample_rate / baud;

    memset(demodulator, 0, sizeof(*demodulator));
    demodulator->sample_rate = sample_rate;
    demodulator->baud = baud;
    demodulator->smooth_shift =
        log2_floor(samples_per_bit / POCSAG_RX_SMOOTH_DIV);
    demodulator->fast_shift = log2_floor(samples_per_bit * POCSAG_RX_FAST_BITS);
    demodulator->slow_shift = log2_floor(samples_per_bit * POCSAG_RX_SLOW_BITS);
    return true;
}

static void start_capture(struct pocsag_demodulator *demodulator)
{
    const uint32_t word = demodulator->sync_shift;

    memset(demodulator->frame, 0, sizeof(demodulator->frame));
    demodulator->frame[0] = (uint8_t)(word >> 24);
    demodulator->frame[1] = (uint8_t)(word >> 16);
    demodulator->frame[2] = (uint8_t)(word >> 8);
    demodulator->frame[3] = (uint8_t)word;
    demodulator->capture_bits = 32U;
    demodulator->capturing = true;
}

static void capture_bit(struct pocsag_demodulator *demodulator,
                        const bool received_bit)
{
    if (!demodulator->capturing) {
        demodulator->sync_shift = (demodulator->sync_shift << 1)
                                | (received_bit ? 1U : 0U);
        if (demodulator->sync_bits < 32U)
            demodulator->sync_bits++;

        if ((demodulator->sync_bits == 32U)
            && (pocsag_checkSync(demodulator->sync_shift) != 0))
            start_capture(demodulator);
        return;
    }

    if (received_bit)
        demodulator->frame[demodulator->capture_bits >> 3] |=
            (uint8_t)(1U << (7U - (demodulator->capture_bits & 7U)));

    demodulator->capture_bits++;
}

/*
 * Low-pass one sample and take the mean off it.
 *
 * @return the sample relative to the threshold, Q8: negative below it.
 */
static int32_t centre(struct pocsag_demodulator *demodulator,
                      const int16_t sample)
{
    const int32_t input = (int32_t)sample * 256;

    if (!demodulator->primed) {
        demodulator->smooth = input;
        demodulator->mean = input;
        demodulator->primed = 1;
    }

    demodulator->smooth += (input - demodulator->smooth)
                        >> demodulator->smooth_shift;

    const uint8_t shift = demodulator->capturing ? demodulator->slow_shift :
                                                   demodulator->fast_shift;
    demodulator->mean += (demodulator->smooth - demodulator->mean) >> shift;

    return demodulator->smooth - demodulator->mean;
}

/*
 * Follow the bit clock. The phase wraps at a bit boundary, where an edge
 * belongs: the first edge sets the clock, later ones pull it half way, so
 * a noise spike moves it less than a real edge does.
 */
static void track_edge(struct pocsag_demodulator *demodulator)
{
    const uint32_t rate = demodulator->sample_rate;

    if (!demodulator->timing_locked) {
        demodulator->bit_phase = 0U;
        demodulator->integral = 0;
        demodulator->timing_locked = 1;
        return;
    }

    // How far the clock is from the edge, signed, half of it corrected
    if (demodulator->bit_phase < (rate / 2U))
        demodulator->bit_phase -= demodulator->bit_phase / 2U;
    else
        demodulator->bit_phase += (rate - demodulator->bit_phase) / 2U;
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

    const size_t frame_bits = sizeof(demodulator->frame) * 8U;

    for (size_t i = 0; i < sample_count; i++) {
        const int32_t value = centre(demodulator, samples[i]);
        const bool level = value < 0;

        if (level != demodulator->level)
            track_edge(demodulator);
        demodulator->level = level;

        if (!demodulator->timing_locked)
            continue;

        // Integrate over the bit, decide at its end
        demodulator->integral += value >> 8;
        demodulator->bit_phase += demodulator->baud;
        if (demodulator->bit_phase < demodulator->sample_rate)
            continue;

        demodulator->bit_phase -= demodulator->sample_rate;
        const bool bit = demodulator->integral < 0;
        demodulator->integral = 0;
        capture_bit(demodulator, bit);
        if (!demodulator->capturing || (demodulator->capture_bits < frame_bits))
            continue;

        const bool decoded =
            pocsag_decode(demodulator->frame, sizeof(demodulator->frame),
                          POCSAG_ANY_RIC, sender, message, message_capacity);
        demodulator->capturing = 0;
        demodulator->capture_bits = 0U;
        demodulator->sync_bits = 0U;
        demodulator->sync_shift = 0U;
        if (decoded)
            return true;
    }

    return false;
}

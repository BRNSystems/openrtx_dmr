/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ax25.h"

#include <math.h>
#include <string.h>

#define AX25_MARK_HZ 1200U
#define AX25_SPACE_HZ 2200U
#define AX25_BAUD 1200U
#define AX25_SAMPLES_PER_BIT 20U
#define AX25_PI 3.14159265358979323846
#define AX25_SIGNAL_FLOOR 1000.0f
#define AX25_TONE_RATIO 0.18f

static float goertzel_power(const float q1, const float q2,
                            const float coefficient)
{
    return q1 * q1 + q2 * q2 - coefficient * q1 * q2;
}

static bool decode_flag_frame(struct ax25_afsk_phase *phase,
                              struct ax25_address *destination,
                              struct ax25_address *source,
                              uint8_t *information,
                              const size_t information_capacity,
                              size_t *information_length)
{
    const uint16_t flagStart = (uint16_t)(phase->bit_count - 8U);
    bool decoded = false;

    decoded = ax25_decode_ui(phase->bits, sizeof(phase->bits),
                             phase->bit_count, destination, source,
                             information, information_capacity,
                             information_length);

    if (!decoded && phase->have_flag &&
        (flagStart > phase->previous_flag + 8U)) {
        const size_t frameBits = phase->bit_count - phase->previous_flag;
        uint8_t frame[AX25_AFSK_MAX_FRAME_BITS / 8U] = {0};
        for (size_t bit = 0U; bit < frameBits; bit++) {
            const size_t sourceBit = phase->previous_flag + bit;
            if ((phase->bits[sourceBit >> 3] &
                 (1U << (sourceBit & 7U))) != 0U)
                frame[bit >> 3] |= (uint8_t)(1U << (bit & 7U));
        }
        decoded = ax25_decode_ui(frame, sizeof(frame), frameBits, destination,
                                 source, information, information_capacity,
                                 information_length);
    }

    phase->previous_flag = flagStart;
    phase->have_flag = true;
    return decoded;
}

static bool append_bit(struct ax25_afsk_phase *phase, const bool bit,
                       struct ax25_address *destination,
                       struct ax25_address *source, uint8_t *information,
                       const size_t information_capacity,
                       size_t *information_length)
{
    if (phase->bit_count >= AX25_AFSK_MAX_FRAME_BITS) {
        memset(phase->bits, 0, sizeof(phase->bits));
        phase->bit_count = 0U;
        phase->rolling_bits = 0U;
        phase->rolling_count = 0U;
        phase->have_flag = false;
    }

    const uint16_t position = phase->bit_count++;
    if (bit)
        phase->bits[position >> 3] |= (uint8_t)(1U << (position & 7U));
    else
        phase->bits[position >> 3] &= (uint8_t)~(1U << (position & 7U));

    phase->rolling_bits = (uint8_t)((phase->rolling_bits >> 1) |
                                    (bit ? 0x80U : 0U));
    if (phase->rolling_count < 8U) {
        phase->rolling_count++;
        return false;
    }

    if (phase->rolling_bits != 0x7EU)
        return false;

    return decode_flag_frame(phase, destination, source, information,
                             information_capacity, information_length);
}

static bool process_window(struct ax25_afsk_decoder *decoder,
                           struct ax25_afsk_phase *phase,
                           struct ax25_address *destination,
                           struct ax25_address *source, uint8_t *information,
                           const size_t information_capacity,
                           size_t *information_length)
{
    const float markPower = goertzel_power(phase->mark_q1, phase->mark_q2,
                                           decoder->mark_coefficient);
    const float spacePower = goertzel_power(phase->space_q1, phase->space_q2,
                                            decoder->space_coefficient);
    const float totalPower = markPower + spacePower;
    const float energy = phase->energy;
    phase->mark_q1 = 0.0f;
    phase->mark_q2 = 0.0f;
    phase->space_q1 = 0.0f;
    phase->space_q2 = 0.0f;
    phase->energy = 0.0f;
    phase->sample_count = 0U;

    if (totalPower < AX25_SIGNAL_FLOOR)
        return false;

    if (totalPower < energy * AX25_SAMPLES_PER_BIT * AX25_TONE_RATIO)
        return false;

    const bool mark = markPower > spacePower;
    const bool bit = mark == phase->previous_mark;
    phase->previous_mark = mark;
    phase->have_tone = true;
    return append_bit(phase, bit, destination, source, information,
                      information_capacity, information_length);
}

bool ax25_afsk_decoder_init(struct ax25_afsk_decoder *decoder,
                            const uint32_t sample_rate)
{
    if ((decoder == NULL) || (sample_rate != 24000U))
        return false;

    memset(decoder, 0, sizeof(*decoder));
    decoder->sample_rate = sample_rate;
    decoder->mark_coefficient =
        2.0f * cosf((float)(2.0 * AX25_PI * AX25_MARK_HZ / sample_rate));
    decoder->space_coefficient =
        2.0f * cosf((float)(2.0 * AX25_PI * AX25_SPACE_HZ / sample_rate));
    for (size_t i = 0U; i < AX25_AFSK_PHASE_COUNT; i++)
        decoder->phases[i].previous_mark = true;
    return true;
}

bool ax25_afsk_decoder_process(struct ax25_afsk_decoder *decoder,
                               const int16_t *samples,
                               const size_t sample_count,
                               struct ax25_address *destination,
                               struct ax25_address *source,
                               uint8_t *information,
                               const size_t information_capacity,
                               size_t *information_length)
{
    if ((information_length != NULL) && (information_capacity > 0U))
        *information_length = 0U;
    if ((decoder == NULL) || (samples == NULL) || (destination == NULL) ||
        (source == NULL) || (information == NULL) ||
        (information_length == NULL))
        return false;

    for (size_t sample = 0U; sample < sample_count; sample++) {
        const uint32_t position = decoder->sample_position++;
        const float input = (float)samples[sample];
        for (size_t phaseIndex = 0U; phaseIndex < AX25_AFSK_PHASE_COUNT;
             phaseIndex++) {
            if (position < phaseIndex)
                continue;

            struct ax25_afsk_phase *phase = &decoder->phases[phaseIndex];
            const float markQ0 = input + decoder->mark_coefficient *
                                             phase->mark_q1 - phase->mark_q2;
            phase->mark_q2 = phase->mark_q1;
            phase->mark_q1 = markQ0;
            const float spaceQ0 = input + decoder->space_coefficient *
                                              phase->space_q1 - phase->space_q2;
            phase->space_q2 = phase->space_q1;
            phase->space_q1 = spaceQ0;
            phase->energy += input * input;
            if (++phase->sample_count == AX25_SAMPLES_PER_BIT &&
                process_window(decoder, phase, destination, source,
                               information, information_capacity,
                               information_length))
                return true;
        }
    }

    return false;
}

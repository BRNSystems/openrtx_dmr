/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/rtty.h"

#include <math.h>
#include <string.h>

#define RTTY_PI 3.14159265358979323846
#define RTTY_FRAME_IDLE 7U

struct rtty_character
{
    char letter;
    char figure;
};

static const struct rtty_character ita2_table[32] = {
    {'\0', '\0'}, {'E', '3'}, {'\n', '\n'}, {'A', '-'},
    {' ', ' '},   {'S', '\''}, {'I', '8'},  {'U', '7'},
    {'\r', '\r'}, {'D', '$'}, {'R', '4'}, {'J', '\a'},
    {'N', ','},   {'F', '!'}, {'C', ':'}, {'K', '('},
    {'T', '5'},   {'Z', '"'}, {'L', ')'}, {'W', '2'},
    {'H', '#'},   {'Y', '6'}, {'P', '0'}, {'Q', '1'},
    {'O', '9'},   {'B', '?'}, {'G', '&'}, {'\0', '\0'},
    {'M', '.'},   {'X', '/'}, {'V', ';'}, {'\0', '\0'},
};

static bool lookup_character(const char character, uint8_t *code,
                             bool *figures)
{
    char normalized = character;

    if ((normalized >= 'a') && (normalized <= 'z'))
        normalized = (char)(normalized - 'a' + 'A');

    for (uint8_t i = 1U; i < 31U; i++) {
        if (i == 27U)
            continue;
        if (ita2_table[i].letter == normalized) {
            *code = i;
            *figures = false;
            return true;
        }
        if (ita2_table[i].figure == normalized) {
            *code = i;
            *figures = true;
            return true;
        }
    }

    return false;
}

static bool validate_text(const char *text, const size_t text_length)
{
    if ((text == NULL) || (text_length == 0U))
        return false;

    for (size_t i = 0; i < text_length; i++) {
        uint8_t code;
        bool figures;
        if (!lookup_character(text[i], &code, &figures))
            return false;
    }

    return true;
}

static bool load_code(struct rtty_encoder *encoder)
{
    bool desired_figures;
    uint8_t code;

    if (encoder->pending_character) {
        code = encoder->pending_code;
        encoder->pending_character = false;
        desired_figures = encoder->figures;
    } else {
        if (encoder->text_position >= encoder->text_length)
            return false;

        if (!lookup_character(encoder->text[encoder->text_position++],
                              &code, &desired_figures))
            return false;

        if (desired_figures != encoder->figures) {
            encoder->pending_character = true;
            encoder->pending_code = code;
            encoder->figures = desired_figures;
            code = desired_figures ? 27U : 31U;
        }
    }

    encoder->frame_code = code;
    encoder->frame_stage = 0U;
    return true;
}

static bool next_segment(struct rtty_encoder *encoder)
{
    if (encoder->preamble_pending) {
        encoder->current_mark = true;
        encoder->half_bits_left = 4U;
        encoder->preamble_pending = false;
        return true;
    }

    if (encoder->frame_stage == RTTY_FRAME_IDLE) {
        if (!load_code(encoder)) {
            encoder->finished = true;
            return false;
        }
    }

    if (encoder->frame_stage == 0U) {
        encoder->current_mark = false;
        encoder->half_bits_left = 2U;
        encoder->frame_stage++;
        return true;
    }

    if (encoder->frame_stage <= 5U) {
        const uint8_t bit = (uint8_t)(encoder->frame_stage - 1U);
        encoder->current_mark = ((encoder->frame_code >> bit) & 1U) != 0U;
        encoder->half_bits_left = 2U;
        encoder->frame_stage++;
        return true;
    }

    encoder->current_mark = true;
    encoder->half_bits_left = 3U;
    encoder->frame_stage = RTTY_FRAME_IDLE;
    return true;
}

static bool decode_ita2(struct rtty_decoder *decoder, char *character)
{
    if (decoder->frame_code == 27U) {
        decoder->figures = true;
        return false;
    }
    if (decoder->frame_code == 31U) {
        decoder->figures = false;
        return false;
    }

    *character = decoder->figures ? ita2_table[decoder->frame_code].figure
                                  : ita2_table[decoder->frame_code].letter;
    return (*character != '\0') && (*character != '\a');
}

static bool decode_sample(struct rtty_decoder *decoder, const int16_t sample,
                          char *character)
{
    const float input = (float)sample;
    const float mixed_i = input * decoder->oscillator_cos;
    const float mixed_q = 0.0f - input * decoder->oscillator_sin;
    const float alpha = 0.02f;

    decoder->in_phase += alpha * (mixed_i - decoder->in_phase);
    decoder->quadrature += alpha * (mixed_q - decoder->quadrature);

    const float metric = decoder->previous_in_phase * decoder->quadrature -
                         decoder->previous_quadrature * decoder->in_phase;
    decoder->frequency_metric += 0.01f *
                                 (metric - decoder->frequency_metric);
    const float energy = decoder->in_phase * decoder->in_phase +
                         decoder->quadrature * decoder->quadrature;
    if (energy > 64.0f && (decoder->frequency_metric > 0.0f ||
                           decoder->frequency_metric < 0.0f))
        decoder->mark = decoder->frequency_metric < 0.0f;

    decoder->previous_in_phase = decoder->in_phase;
    decoder->previous_quadrature = decoder->quadrature;

    const float previous_cos = decoder->oscillator_cos;
    const float previous_sin = decoder->oscillator_sin;
    decoder->oscillator_cos = previous_cos * decoder->oscillator_cos_step -
                              previous_sin * decoder->oscillator_sin_step;
    decoder->oscillator_sin = previous_sin * decoder->oscillator_cos_step +
                              previous_cos * decoder->oscillator_sin_step;

    if (!decoder->receiving && (energy > 64.0f)) {
        const uint32_t bit_samples = (uint32_t)(
            ((uint64_t)decoder->sample_rate * 1000ULL) /
            decoder->baud_millihz);

        if (decoder->previous_mark && !decoder->mark &&
            decoder->start_armed) {
            decoder->receiving = true;
            decoder->half_ticks = 0U;
            decoder->frame_code = 0U;
            decoder->data_bit = 0U;
            decoder->bit_phase = 0U;
            decoder->start_armed = false;
            decoder->mark_run_samples = 0U;
        } else if (decoder->mark) {
            if (decoder->mark_run_samples < bit_samples)
                decoder->mark_run_samples++;
            if (decoder->mark_run_samples >= bit_samples)
                decoder->start_armed = true;
        } else {
            decoder->mark_run_samples = 0U;
            decoder->start_armed = false;
        }
    }

    if (energy > 64.0f)
        decoder->previous_mark = decoder->mark;

    if (!decoder->receiving)
        return false;

    const uint64_t threshold = (uint64_t)decoder->sample_rate * 1000ULL;
    decoder->bit_phase += (uint64_t)decoder->baud_millihz * 2ULL;
    if (decoder->bit_phase < threshold)
        return false;

    decoder->bit_phase -= threshold;
    decoder->half_ticks++;

    if (decoder->half_ticks == 1U) {
        if (decoder->mark) {
            decoder->receiving = false;
            return false;
        }
        return false;
    }

    if ((decoder->half_ticks >= 3U) && (decoder->half_ticks <= 11U) &&
        ((decoder->half_ticks & 1U) != 0U)) {
        const uint8_t bit = (uint8_t)((decoder->half_ticks - 3U) / 2U);
        if (decoder->mark)
            decoder->frame_code |= (uint8_t)(1U << bit);
        decoder->data_bit++;
        return false;
    }

    if (decoder->half_ticks == 13U) {
        const bool valid_stop = decoder->mark;
        decoder->receiving = false;
        decoder->start_armed = valid_stop;
        decoder->mark_run_samples = valid_stop
                                        ? (uint32_t)(((uint64_t)decoder->sample_rate * 1000ULL) /
                                                     decoder->baud_millihz)
                                        : 0U;
        return valid_stop && decode_ita2(decoder, character);
    }

    return false;
}

bool rtty_encoder_init(struct rtty_encoder *encoder, const char *text,
                       const size_t text_length, const uint32_t sample_rate,
                       const uint32_t baud_millihz, const uint16_t mark_hz,
                       const uint16_t space_hz, const uint16_t amplitude)
{
    if ((encoder == NULL) || !validate_text(text, text_length) ||
        (sample_rate < 8000U) || (sample_rate > 192000U) ||
        (baud_millihz == 0U) || (baud_millihz > 10000000U) ||
        (2ULL * baud_millihz >= (uint64_t)sample_rate * 1000ULL) ||
        (mark_hz == 0U) || (space_hz == 0U) ||
        (mark_hz >= sample_rate / 2U) || (space_hz >= sample_rate / 2U) ||
        (mark_hz == space_hz) || (amplitude == 0U) || (amplitude > 32767U))
        return false;

    memset(encoder, 0, sizeof(*encoder));
    encoder->text = text;
    encoder->text_length = text_length;
    encoder->sample_rate = sample_rate;
    encoder->baud_millihz = baud_millihz;
    encoder->mark_hz = mark_hz;
    encoder->space_hz = space_hz;
    encoder->amplitude = amplitude;
    encoder->frame_stage = RTTY_FRAME_IDLE;
    encoder->preamble_pending = true;
    encoder->sample_phase_step = baud_millihz;
    encoder->mark_phase_step = (uint32_t)(4294967296.0 * mark_hz / sample_rate);
    encoder->space_phase_step = (uint32_t)(4294967296.0 * space_hz / sample_rate);
    encoder->phase_step = encoder->space_phase_step;
    return true;
}

bool rtty_decoder_init(struct rtty_decoder *decoder, const uint32_t sample_rate,
                       const uint32_t baud_millihz, const uint16_t mark_hz,
                       const uint16_t space_hz)
{
    if ((decoder == NULL) || (sample_rate < 8000U) ||
        (sample_rate > 192000U) || (baud_millihz == 0U) ||
        (baud_millihz > 10000000U) ||
        (2ULL * baud_millihz >= (uint64_t)sample_rate * 1000ULL) ||
        (mark_hz == 0U) || (space_hz == 0U) ||
        (mark_hz >= sample_rate / 2U) || (space_hz >= sample_rate / 2U) ||
        (mark_hz == space_hz))
        return false;

    memset(decoder, 0, sizeof(*decoder));
    decoder->sample_rate = sample_rate;
    decoder->baud_millihz = baud_millihz;
    decoder->oscillator_cos = 1.0f;
    decoder->oscillator_sin_step = sinf((float)(2.0 * RTTY_PI *
                                               ((mark_hz + space_hz) / 2U) /
                                               sample_rate));
    decoder->oscillator_cos_step = cosf((float)(2.0 * RTTY_PI *
                                                ((mark_hz + space_hz) / 2U) /
                                                sample_rate));
    decoder->previous_mark = true;
    decoder->mark = true;
    return true;
}

size_t rtty_decode_samples(struct rtty_decoder *decoder,
                           const int16_t *samples, const size_t sample_count,
                           char *output, const size_t capacity)
{
    if ((decoder == NULL) || (samples == NULL) || (output == NULL))
        return 0U;

    size_t output_count = 0U;
    for (size_t i = 0; i < sample_count; i++) {
        char character;
        if (decode_sample(decoder, samples[i], &character) &&
            (output_count < capacity))
            output[output_count++] = character;
    }

    return output_count;
}

size_t rtty_generate_samples(struct rtty_encoder *encoder, int16_t *output,
                             const size_t capacity)
{
    if ((encoder == NULL) || (output == NULL) || encoder->finished)
        return 0U;

    size_t generated = 0U;
    const uint64_t phase_threshold = (uint64_t)encoder->sample_rate * 1000ULL;

    while ((generated < capacity) && !encoder->finished) {
        if ((encoder->half_bits_left == 0U) && !next_segment(encoder))
            break;

        encoder->phase_step = encoder->current_mark
                                  ? encoder->mark_phase_step
                                  : encoder->space_phase_step;
        const float sample = (float)encoder->amplitude *
                             sinf((float)((double)encoder->phase *
                                          (2.0 * RTTY_PI / 4294967296.0)));
        output[generated++] = (int16_t)sample;
        encoder->phase += encoder->phase_step;

        encoder->sample_phase += encoder->sample_phase_step * 2ULL;
        while (encoder->sample_phase >= phase_threshold) {
            encoder->sample_phase -= phase_threshold;
            if (encoder->half_bits_left > 0U)
                encoder->half_bits_left--;
            if ((encoder->half_bits_left == 0U) && !next_segment(encoder))
                break;
        }
    }

    return generated;
}
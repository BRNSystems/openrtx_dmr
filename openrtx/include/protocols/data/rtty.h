/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTTY_H
#define RTTY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/dsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/** State for streaming ITA2 RTTY AFSK samples into a caller-owned buffer. */
struct rtty_encoder {
    const char *text;
    size_t text_length;
    size_t text_position;
    uint64_t bit_phase;
    uint32_t sample_rate;
    uint32_t baud_millihz;
    uint32_t phase;
    uint32_t mark_phase_step;
    uint32_t space_phase_step;
    uint32_t phase_step;
    uint64_t sample_phase;
    uint64_t sample_phase_step;
    uint16_t mark_hz;
    uint16_t space_hz;
    uint16_t amplitude;
    uint8_t frame_code;
    uint8_t frame_stage;
    uint8_t half_bits_left;
    uint8_t pending_code;
    bool figures;
    bool pending_character;
    bool current_mark;
    bool finished;
    bool preamble_pending;
};

/** State for streaming ITA2 RTTY AFSK demodulation. */
struct rtty_decoder {
    struct dcBlock dc; ///< DC removal: an ADC may deliver unsigned samples.
    uint32_t sample_rate;
    uint32_t baud_millihz;
    float oscillator_sin;
    float oscillator_cos;
    float oscillator_sin_step;
    float oscillator_cos_step;
    float in_phase;
    float quadrature;
    float previous_in_phase;
    float previous_quadrature;
    float frequency_metric;
    uint64_t bit_phase;
    uint8_t half_ticks;
    uint8_t frame_code;
    uint8_t data_bit;
    uint32_t mark_run_samples;
    bool mark;
    bool previous_mark;
    bool receiving;
    bool figures;
    bool start_armed;
};

/**
 * Initialise a streaming 5-bit ITA2/RTTY AFSK encoder.
 *
 * Supported text is ASCII letters, digits, common punctuation, space, CR,
 * and LF. Standard start/data/stop framing is used: one start bit, five data
 * bits sent least-significant bit first, and 1.5 stop bits. `baud_millihz`
 * allows conventional rates such as 45450 for 45.45 baud.
 *
 * @param encoder: caller-owned encoder state.
 * @param text: message to encode; remains in use until generation completes.
 * @param text_length: message length in bytes.
 * @param sample_rate: output rate in samples per second.
 * @param baud_millihz: bit rate in millibaud.
 * @param mark_hz: audio frequency for logical mark (1).
 * @param space_hz: audio frequency for logical space (0).
 * @param amplitude: peak output amplitude, from 1 through 32767.
 * @return true on success.
 */
bool rtty_encoder_init(struct rtty_encoder *encoder, const char *text,
                       size_t text_length, uint32_t sample_rate,
                       uint32_t baud_millihz, uint16_t mark_hz,
                       uint16_t space_hz, uint16_t amplitude);

/**
 * Generate up to `capacity` mono PCM samples.
 *
 * @return number of samples produced; zero after the message is complete.
 */
size_t rtty_generate_samples(struct rtty_encoder *encoder, int16_t *output,
                             size_t capacity);

/**
 * Initialise a streaming RTTY decoder for discriminator audio samples.
 *
 * @param decoder: caller-owned decoder state.
 * @param sample_rate: input sample rate in samples per second.
 * @param baud_millihz: bit rate in millibaud.
 * @param mark_hz: audio frequency for logical mark (1).
 * @param space_hz: audio frequency for logical space (0).
 * @return true on success.
 */
bool rtty_decoder_init(struct rtty_decoder *decoder, uint32_t sample_rate,
                       uint32_t baud_millihz, uint16_t mark_hz,
                       uint16_t space_hz);

/**
 * Demodulate audio samples into decoded ITA2 characters.
 *
 * The output buffer must have room for every character completed while
 * processing this block. Unsupported control codes are ignored.
 *
 * @return number of decoded characters written.
 */
size_t rtty_decode_samples(struct rtty_decoder *decoder, const int16_t *samples,
                           size_t sample_count, char *output, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif // RTTY_H
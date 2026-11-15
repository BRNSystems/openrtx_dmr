/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AX25_H
#define AX25_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AX25_CALLSIGN_LENGTH 6U
#define AX25_MAX_PATH 2U
#define AX25_AFSK_PHASE_COUNT 20U
#define AX25_AFSK_MAX_FRAME_BITS 4096U

struct ax25_address
{
    char callsign[AX25_CALLSIGN_LENGTH + 1U];
    uint8_t ssid;
};

/**
 * Encode an AX.25 UI frame with LSB-first HDLC bit packing.
 *
 * The output includes one opening and one closing 0x7E flag; bit stuffing is
 * applied to the address/control/PID/information/FCS body only. At most two
 * digipeater path addresses are supported.
 *
 * @return true on success.
 */
bool ax25_encode_ui(const struct ax25_address *destination,
                    const struct ax25_address *source,
                    const struct ax25_address *path, size_t path_length,
                    const uint8_t *information, size_t information_length,
                    uint8_t *output, size_t capacity, size_t *output_bits);

/** State for streaming an LSB-first AX.25 frame as 1200-baud AFSK samples. */
struct ax25_modulator
{
    const uint8_t *frame;
    size_t bit_count;
    size_t bit_position;
    uint64_t sample_phase;
    uint32_t sample_rate;
    uint32_t phase;
    uint32_t mark_phase_step;
    uint32_t space_phase_step;
    uint32_t phase_step;
    uint16_t baud;
    uint16_t amplitude;
    bool mark;
};

struct ax25_afsk_phase
{
    float mark_q1;
    float mark_q2;
    float space_q1;
    float space_q2;
    float energy;
    uint16_t sample_count;
    uint16_t bit_count;
    uint16_t previous_flag;
    uint8_t rolling_bits;
    uint8_t rolling_count;
    uint8_t bits[AX25_AFSK_MAX_FRAME_BITS / 8U];
    bool previous_mark;
    bool have_tone;
    bool have_flag;
};

struct ax25_afsk_decoder
{
    struct ax25_afsk_phase phases[AX25_AFSK_PHASE_COUNT];
    uint32_t sample_rate;
    float mark_coefficient;
    float space_coefficient;
    uint32_t sample_position;
};

/** Initialise a 1200-baud AX.25 NRZI AFSK waveform generator. */
bool ax25_modulator_init(struct ax25_modulator *modulator,
                         const uint8_t *frame, size_t frame_capacity,
                         size_t bit_count, uint32_t sample_rate,
                         uint16_t amplitude);

/** Generate up to capacity samples; returns zero at frame completion. */
size_t ax25_modulator_generate(struct ax25_modulator *modulator,
                               int16_t *output, size_t capacity);

/** Initialize a 1200-baud 1200/2200 Hz Bell-202 receiver at 24 kHz. */
bool ax25_afsk_decoder_init(struct ax25_afsk_decoder *decoder,
                            uint32_t sample_rate);

/** Decode one audio block, returning true when a valid UI frame is recovered. */
bool ax25_afsk_decoder_process(struct ax25_afsk_decoder *decoder,
                               const int16_t *samples, size_t sample_count,
                               struct ax25_address *destination,
                               struct ax25_address *source,
                               uint8_t *information,
                               size_t information_capacity,
                               size_t *information_length);

/**
 * Decode one packed LSB-first AX.25 UI frame, including its opening/closing
 * flags and bit-stuffed body. `information_length` receives the payload size.
 */
bool ax25_decode_ui(const uint8_t *frame, size_t frame_capacity,
                    size_t frame_bits, struct ax25_address *destination,
                    struct ax25_address *source, uint8_t *information,
                    size_t information_capacity, size_t *information_length);

#ifdef __cplusplus
}
#endif

#endif // AX25_H
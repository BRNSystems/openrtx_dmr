/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CW_H
#define CW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/dsp.h"

#include "protocols/data/ook.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CW_MAX_TEXT_LENGTH 52U
#define CW_DEFAULT_TONE_HZ 700U

enum cw_keying_mode {
    CW_KEYING_CARRIER = 0,
    CW_KEYING_AUDIO = 1,
};

struct cw_decoder {
    struct dcBlock dc; ///< DC removal: an ADC may deliver unsigned samples.
    uint32_t sample_rate;
    uint32_t dot_samples;
    float tone_coefficient;
    uint32_t window_samples;
    uint32_t window_count;
    uint32_t mark_samples;
    uint32_t gap_samples;
    float goertzel_q1;
    float goertzel_q2;
    float energy;
    char symbols[8];
    uint8_t symbol_count;
    bool keyed;
    bool character_decoded;
    bool space_decoded;
};

/** Convert printable Morse text into keyed-carrier dot/dash/gap durations. */
bool cw_encode(const char *text, size_t text_length, uint8_t words_per_minute,
               struct ook_pulse *output, size_t capacity, size_t *count);

/** Initialize a keyed-audio Morse decoder with the expected WPM and tone. */
bool cw_decoder_init(struct cw_decoder *decoder, uint32_t sample_rate,
                     uint8_t words_per_minute, uint16_t tone_hz);

/** Decode one PCM block, appending completed characters to output. */
size_t cw_decoder_process(struct cw_decoder *decoder, const int16_t *samples,
                          size_t sample_count, char *output,
                          size_t output_capacity);

#ifdef __cplusplus
}
#endif

#endif // CW_H

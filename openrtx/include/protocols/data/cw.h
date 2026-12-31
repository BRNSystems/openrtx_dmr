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

#define CW_DECODER_TONES 9      ///< Pitches looked for, 75 Hz apart.
#define CW_DECODER_INTERVALS 12 ///< Marks and gaps the speed comes from.
#define CW_DECODER_SYMBOLS 7    ///< Longest character, and one more.

/**
 * Decoder of Morse code in audio. It follows the pitch, 300 Hz around the one
 * given, and the speed of the sender, 5 to 50 words per minute: the length of
 * a dot comes from the shortest of the last marks and gaps, as soon as there
 * are long and short ones. A character is told into dots and dashes when it is
 * complete, so its own marks count too.
 */
struct cw_decoder {
    struct dcBlock dc; ///< DC removal: an ADC may deliver unsigned samples.
    float coefficients[CW_DECODER_TONES];
    float q1[CW_DECODER_TONES];
    float q2[CW_DECODER_TONES];
    float energy;
    float dot;               ///< Length of a dot, windows.
    uint32_t window_samples; ///< Samples of a window, 10 ms.
    uint32_t window_count;   ///< Samples in the window so far.
    uint16_t length;         ///< Windows of the mark or gap under way.
    uint16_t intervals[CW_DECODER_INTERVALS]; ///< Last ones, windows.
    uint16_t marks[CW_DECODER_SYMBOLS];       ///< Of the character.
    uint8_t interval_count;
    uint8_t mark_count;
    uint8_t opposite;       ///< Windows that contradict keyed, a glitch yet.
    bool keyed;             ///< A mark is under way.
    bool character_decoded; ///< In the gap after a character.
    bool space_decoded;     ///< ... and after a word.
};

/** Convert printable Morse text into keyed-carrier dot/dash/gap durations. */
bool cw_encode(const char *text, size_t text_length, uint8_t words_per_minute,
               struct ook_pulse *output, size_t capacity, size_t *count);

/** Initialize a keyed-audio Morse decoder; speed and tone to start from. */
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

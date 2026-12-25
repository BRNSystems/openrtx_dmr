/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/cw.h"

#include <math.h>
#include <string.h>

struct cw_character {
    char character;
    const char *pattern;
};

static const struct cw_character MORSE_TABLE[] = {
    { 'A', ".-" },     { 'B', "-..." },   { 'C', "-.-." },   { 'D', "-.." },
    { 'E', "." },      { 'F', "..-." },   { 'G', "--." },    { 'H', "...." },
    { 'I', ".." },     { 'J', ".---" },   { 'K', "-.-" },    { 'L', ".-.." },
    { 'M', "--" },     { 'N', "-." },     { 'O', "---" },    { 'P', ".--." },
    { 'Q', "--.-" },   { 'R', ".-." },    { 'S', "..." },    { 'T', "-" },
    { 'U', "..-" },    { 'V', "...-" },   { 'W', ".--" },    { 'X', "-..-" },
    { 'Y', "-.--" },   { 'Z', "--.." },   { '0', "-----" },  { '1', ".----" },
    { '2', "..---" },  { '3', "...--" },  { '4', "....-" },  { '5', "....." },
    { '6', "-...." },  { '7', "--..." },  { '8', "---.." },  { '9', "----." },
    { '.', ".-.-.-" }, { ',', "--..--" }, { '?', "..--.." }, { '/', "-..-." },
    { '-', "-....-" },
};

static const char *morse_pattern(const char character)
{
    char normalized = character;
    if ((normalized >= 'a') && (normalized <= 'z'))
        normalized = (char)(normalized - 'a' + 'A');

    for (size_t i = 0; i < sizeof(MORSE_TABLE) / sizeof(MORSE_TABLE[0]); i++)
        if (MORSE_TABLE[i].character == normalized)
            return MORSE_TABLE[i].pattern;
    return NULL;
}

static char morse_character(const char *pattern)
{
    for (size_t i = 0; i < sizeof(MORSE_TABLE) / sizeof(MORSE_TABLE[0]); i++)
        if (strcmp(MORSE_TABLE[i].pattern, pattern) == 0)
            return MORSE_TABLE[i].character;
    return '?';
}

static size_t character_pulse_count(const char *pattern)
{
    return pattern == NULL ? 0U : 2U * strlen(pattern);
}

bool cw_encode(const char *text, const size_t text_length,
               const uint8_t words_per_minute, struct ook_pulse *output,
               const size_t capacity, size_t *count)
{
    if (count != NULL)
        *count = 0U;
    if ((count == NULL) || (text == NULL) || (output == NULL)
        || (text_length == 0U) || (text_length > CW_MAX_TEXT_LENGTH)
        || (words_per_minute < 5U) || (words_per_minute > 60U))
        return false;

    size_t required = 0U;
    bool haveInputCharacter = false;
    bool previousWasSpace = false;
    for (size_t i = 0; i < text_length; i++) {
        if (text[i] == ' ') {
            previousWasSpace = true;
            continue;
        }

        const char *pattern = morse_pattern(text[i]);
        if (pattern == NULL)
            return false;
        required += character_pulse_count(pattern);
        if (haveInputCharacter && previousWasSpace)
            required++;
        haveInputCharacter = true;
        previousWasSpace = false;
    }
    if ((required == 0U) || (capacity < required))
        return false;

    const uint32_t dotUs = 1200000U / words_per_minute;
    size_t outputCount = 0U;
    bool haveCharacter = false;
    for (size_t i = 0; i < text_length; i++) {
        if (text[i] == ' ') {
            if (haveCharacter && (i + 1U < text_length)
                && (text[i + 1U] != ' '))
                output[outputCount++] = (struct ook_pulse){ false, 4U * dotUs };
            continue;
        }

        const char *pattern = morse_pattern(text[i]);
        if (haveCharacter)
            output[outputCount - 1U].duration_us += 2U * dotUs;

        for (size_t symbol = 0; pattern[symbol] != '\0'; symbol++) {
            output[outputCount++] = (struct ook_pulse){
                true, (pattern[symbol] == '-') ? 3U * dotUs : dotUs
            };
            output[outputCount++] = (struct ook_pulse){ false, dotUs };
        }
        haveCharacter = true;
    }

    *count = outputCount;
    return true;
}

bool cw_decoder_init(struct cw_decoder *decoder, const uint32_t sample_rate,
                     const uint8_t words_per_minute, const uint16_t tone_hz)
{
    if ((decoder == NULL) || (sample_rate < 8000U) || (sample_rate > 96000U)
        || (words_per_minute < 5U) || (words_per_minute > 60U)
        || (tone_hz < 300U) || (tone_hz >= sample_rate / 2U))
        return false;

    memset(decoder, 0, sizeof(*decoder));
    decoder->sample_rate = sample_rate;
    decoder->dot_samples = (sample_rate * 1200U) / (words_per_minute * 1000U);
    decoder->window_samples = sample_rate / 100U;
    decoder->tone_coefficient =
        2.0f
        * cosf((float)(2.0 * 3.14159265358979323846 * tone_hz / sample_rate));
    return decoder->dot_samples > 0U && decoder->window_samples > 0U;
}

static bool window_is_keyed(const struct cw_decoder *decoder)
{
    if (decoder->energy < 1000.0f)
        return false;

    const float tonePower = decoder->goertzel_q1 * decoder->goertzel_q1
                          + decoder->goertzel_q2 * decoder->goertzel_q2
                          - decoder->tone_coefficient * decoder->goertzel_q1
                                * decoder->goertzel_q2;
    return tonePower > decoder->energy * decoder->window_samples * 0.18f;
}

static bool decode_character(struct cw_decoder *decoder, char *output,
                             const size_t output_capacity, size_t *produced)
{
    if ((decoder->symbol_count == 0U) || (*produced >= output_capacity))
        return false;

    decoder->symbols[decoder->symbol_count] = '\0';
    output[(*produced)++] = morse_character(decoder->symbols);
    decoder->symbol_count = 0U;
    decoder->character_decoded = true;
    return true;
}

static void process_window(struct cw_decoder *decoder, char *output,
                           const size_t output_capacity, size_t *produced)
{
    const bool keyed = window_is_keyed(decoder);
    decoder->goertzel_q1 = 0.0f;
    decoder->goertzel_q2 = 0.0f;
    decoder->energy = 0.0f;
    decoder->window_count = 0U;

    if (keyed) {
        if (!decoder->keyed) {
            decoder->gap_samples = 0U;
            decoder->character_decoded = false;
            decoder->space_decoded = false;
        }
        decoder->mark_samples += decoder->window_samples;
    } else {
        if (decoder->keyed) {
            if (decoder->symbol_count < sizeof(decoder->symbols) - 1U) {
                decoder->symbols[decoder->symbol_count++] =
                    decoder->mark_samples < decoder->dot_samples * 2U ? '.' :
                                                                        '-';
            }
            decoder->mark_samples = 0U;
        }
        decoder->gap_samples += decoder->window_samples;
        const uint32_t characterGap = decoder->dot_samples * 5U / 2U;
        const uint32_t wordGap = decoder->dot_samples * 11U / 2U;
        if (!decoder->character_decoded
            && (decoder->gap_samples >= characterGap))
            decode_character(decoder, output, output_capacity, produced);
        if (decoder->character_decoded && !decoder->space_decoded
            && (decoder->gap_samples >= wordGap)
            && (*produced < output_capacity)) {
            output[(*produced)++] = ' ';
            decoder->space_decoded = true;
        }
    }
    decoder->keyed = keyed;
}

size_t cw_decoder_process(struct cw_decoder *decoder, const int16_t *samples,
                          const size_t sample_count, char *output,
                          const size_t output_capacity)
{
    if ((decoder == NULL) || (samples == NULL) || (output == NULL)
        || (output_capacity == 0U))
        return 0U;

    size_t produced = 0U;
    for (size_t i = 0U; i < sample_count; i++) {
        const float sample = (float)dsp_dcBlockFilter(&decoder->dc,
                                                       samples[i]);
        const float q0 = sample
                       + decoder->tone_coefficient * decoder->goertzel_q1
                       - decoder->goertzel_q2;
        decoder->goertzel_q2 = decoder->goertzel_q1;
        decoder->goertzel_q1 = q0;
        decoder->energy += sample * sample;

        if (++decoder->window_count >= decoder->window_samples)
            process_window(decoder, output, output_capacity, &produced);
    }
    return produced;
}

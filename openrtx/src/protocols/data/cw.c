/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/cw.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_MS 10U       ///< Time over which a tone is looked for.
#define GLITCH_WINDOWS 2U   ///< Windows that make a change.
#define TONE_STEP_HZ 75.0f  ///< Between the pitches looked for.
#define MIN_ENERGY 1000.0f  ///< Of a window that is not silent.
#define MIN_SHARE 0.18f     ///< Power in the tone; one alone has 0.5.
#define MIN_DOT 2.0f        ///< Shortest dot, windows: 60 words per minute.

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
    decoder->window_samples = sample_rate * WINDOW_MS / 1000U;
    decoder->dot = 1200.0f / (float)(words_per_minute * WINDOW_MS);
    decoder->character_decoded = true;
    decoder->space_decoded = true;
    for (size_t i = 0U; i < CW_DECODER_TONES; i++) {
        const float hz = (float)tone_hz
                       + TONE_STEP_HZ
                             * ((float)i - (float)(CW_DECODER_TONES / 2));
        decoder->coefficients[i] =
            2.0f * cosf(2.0f * 3.14159265f * hz / (float)sample_rate);
    }

    return true;
}

/*
 * End the window: is there a tone in it?
 */
static bool window_is_keyed(struct cw_decoder *decoder)
{
    const float energy = decoder->energy;
    float best = 0.0f;

    for (size_t i = 0U; i < CW_DECODER_TONES; i++) {
        const float q1 = decoder->q1[i];
        const float q2 = decoder->q2[i];
        best = fmaxf(best, (q1 * q1) + (q2 * q2)
                               - (decoder->coefficients[i] * q1 * q2));
        decoder->q1[i] = 0.0f;
        decoder->q2[i] = 0.0f;
    }
    decoder->energy = 0.0f;
    decoder->window_count = 0U;

    return (energy >= MIN_ENERGY)
        && (best > (energy * (float)decoder->window_samples * MIN_SHARE));
}

/*
 * Take the length of a mark or gap that ended, and with it the speed. Marks and
 * gaps of one length do not tell whether they are dots or dashes: then the
 * speed stays.
 */
static void add_interval(struct cw_decoder *decoder, const uint16_t windows)
{
    uint16_t *list = decoder->intervals;

    if (decoder->interval_count == CW_DECODER_INTERVALS) {
        decoder->interval_count--;
        memmove(&list[0], &list[1], decoder->interval_count * sizeof(list[0]));
    }
    list[decoder->interval_count++] = windows;

    uint16_t shortest = UINT16_MAX;
    uint16_t longest = 0U;
    for (size_t i = 0U; i < decoder->interval_count; i++) {
        if (list[i] < shortest)
            shortest = list[i];
        if (list[i] > longest)
            longest = list[i];
    }
    if (longest < (2U * shortest))
        return;

    // The windows cut a dot to one more or one less
    const float limit = (1.7f * (float)shortest) + 0.5f;
    float sum = 0.0f;
    size_t count = 0U;
    for (size_t i = 0U; i < decoder->interval_count; i++) {
        if ((float)list[i] <= limit) {
            sum += (float)list[i];
            count++;
        }
    }
    decoder->dot = fmaxf(sum / (float)count, MIN_DOT);
}

static char decode_character(struct cw_decoder *decoder)
{
    char pattern[CW_DECODER_SYMBOLS + 1];

    for (size_t i = 0U; i < decoder->mark_count; i++)
        pattern[i] = ((float)decoder->marks[i] < (2.0f * decoder->dot)) ? '.' :
                                                                          '-';
    pattern[decoder->mark_count] = '\0';
    decoder->mark_count = 0U;

    return morse_character(pattern);
}

/*
 * The mark or gap under way is over. The first gap after a word says nothing
 * about the speed, however long it is.
 */
static void end_interval(struct cw_decoder *decoder)
{
    if (decoder->keyed) {
        add_interval(decoder, decoder->length);
        if (decoder->mark_count < CW_DECODER_SYMBOLS)
            decoder->marks[decoder->mark_count++] = decoder->length;
        decoder->character_decoded = false;
        decoder->space_decoded = false;
    } else if (!decoder->space_decoded) {
        add_interval(decoder, decoder->length);
    }
}

static void process_window(struct cw_decoder *decoder, char *output,
                           const size_t output_capacity, size_t *produced)
{
    const bool keyed = window_is_keyed(decoder);

    if (decoder->length < UINT16_MAX)
        decoder->length++;

    if (keyed == decoder->keyed) {
        decoder->opposite = 0U;
    } else if (++decoder->opposite >= GLITCH_WINDOWS) {
        // One window alone was a crack or a drop out, two are a change
        decoder->length -= decoder->opposite;
        end_interval(decoder);
        decoder->keyed = keyed;
        decoder->length = decoder->opposite;
        decoder->opposite = 0U;
    }

    if (decoder->keyed || (*produced >= output_capacity))
        return;

    const float gap = (float)(decoder->length - decoder->opposite);
    if (!decoder->character_decoded && (gap > (2.0f * decoder->dot))) {
        output[(*produced)++] = decode_character(decoder);
        decoder->character_decoded = true;
    } else if (decoder->character_decoded && !decoder->space_decoded
               && (gap > (5.0f * decoder->dot))) {
        output[(*produced)++] = ' ';
        decoder->space_decoded = true;
    }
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
        for (size_t t = 0U; t < CW_DECODER_TONES; t++) {
            const float q0 = sample
                           + (decoder->coefficients[t] * decoder->q1[t])
                           - decoder->q2[t];
            decoder->q2[t] = decoder->q1[t];
            decoder->q1[t] = q0;
        }
        decoder->energy += sample * sample;

        if (++decoder->window_count >= decoder->window_samples)
            process_window(decoder, output, output_capacity, &produced);
    }
    return produced;
}

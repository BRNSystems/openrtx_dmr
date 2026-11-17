/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HELL_H
#define HELL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Feld-Hell (Hellschreiber) transmitter: text sent as an on-off keyed audio
 * tone, a facsimile of the characters that a receiver paints line by line,
 * as fldigi or an SDR waterfall do.
 *
 * Each character is HELL_COLUMNS columns, sent left to right; each column is
 * HELL_COLUMN_PIXELS pixels, sent bottom to top: the seven rows of a 5x7
 * font, each sent twice. 245 pixels a second, 2.5 characters a second.
 * Lower case letters are sent as upper case, characters without a glyph as
 * '?'.
 */

#define HELL_TONE_HZ 1000     ///< Audio tone.
#define HELL_PIXEL_RATE 245   ///< Pixels a second.
#define HELL_COLUMNS 7        ///< Columns of a character, spacing included.
#define HELL_COLUMN_PIXELS 14 ///< Pixels of a column.
#define HELL_LEAD_MS 200      ///< Silence before the text, for the PTT.

/**
 * Transmitter state.
 */
struct hell_generator {
    const char *text; ///< Text being sent, not copied.
    size_t len;       ///< Its length.
    uint64_t sample;  ///< Samples generated so far.
    uint64_t leadSamples;
    uint64_t totalSamples;
    uint32_t sampleRate;
    uint32_t tonePhase;
    uint32_t toneStep;
};

/**
 * Whether a pixel of a text is lit.
 *
 * @param text: text.
 * @param len: text length.
 * @param pixel: pixel index, from the first pixel of the first character.
 * @return true if the pixel is lit.
 */
bool hell_pixel(const char *text, const size_t len, const size_t pixel);

/**
 * Prepare the transmission of a text.
 *
 * @param gen: transmitter state.
 * @param text: text to send; must stay valid until the end.
 * @param len: text length.
 * @param sampleRate: audio sample rate, in Hz.
 */
void hell_init(struct hell_generator *gen, const char *text, const size_t len,
               const uint32_t sampleRate);

/**
 * Generate the next audio samples.
 *
 * @param gen: transmitter state.
 * @param out: destination.
 * @param count: samples wanted.
 * @return samples written, fewer than count at the end of the text.
 */
size_t hell_render(struct hell_generator *gen, int16_t *out,
                   const size_t count);

#ifdef __cplusplus
}
#endif

#endif // HELL_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IMA_ADPCM_H
#define IMA_ADPCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * IMA ADPCM, mono blocks in the layout of WAV format 0x11,
 * docs/specs/audio-formats.md. The encoder and the decoder are streams:
 * samples go in or come out in any count, a block at a time.
 */

#define IMA_ADPCM_HEADER_BYTES 4    ///< First sample, step index, zero.
#define IMA_ADPCM_BLOCK_BYTES 84    ///< Bytes of a block.
#define IMA_ADPCM_BLOCK_SAMPLES 161 ///< Samples of a block, with the first.
#define IMA_ADPCM_INDEX_MAX 88      ///< Largest step index.

/**
 * State of an encoder or a decoder.
 */
struct imaAdpcm {
    uint8_t block[IMA_ADPCM_BLOCK_BYTES]; ///< Block being built or read.
    int16_t predictor;                    ///< Last sample reconstructed.
    uint8_t index;                        ///< Step index, 0 - 88.
    uint8_t next;                         ///< Samples of block done.
};

/**
 * Start an encoder: an empty block, step index 0.
 *
 * @param s: the state.
 */
void imaAdpcm_encodeReset(struct imaAdpcm *s);

/**
 * Encode samples into the current block, up to its end. When the block is
 * full (imaAdpcm_blockEnd()) take s->block; the next call starts a new
 * block with the step index reached.
 *
 * @param s: the state.
 * @param in: the samples.
 * @param count: their number.
 * @return the samples taken.
 */
size_t imaAdpcm_encode(struct imaAdpcm *s, const int16_t *in, size_t count);

/**
 * Finish a partially encoded block, padding it to the WAV block size.
 *
 * @param s: encoder state.
 * @return the number of real samples, or zero if no partial block exists.
 */
size_t imaAdpcm_finish(struct imaAdpcm *s);

/**
 * Start a decoder: no block loaded.
 *
 * @param s: the state.
 */
void imaAdpcm_decodeReset(struct imaAdpcm *s);

/**
 * Load the next block to decode. A step index over IMA_ADPCM_INDEX_MAX, as
 * in a damaged file, is taken as the largest.
 *
 * @param s: the state.
 * @param block: IMA_ADPCM_BLOCK_BYTES bytes.
 */
void imaAdpcm_load(struct imaAdpcm *s, const uint8_t *block);

/**
 * Decode samples of the loaded block, up to its end.
 *
 * @param s: the state.
 * @param out: the samples.
 * @param count: the most to write.
 * @return the samples written, 0 once the block ends.
 */
size_t imaAdpcm_decode(struct imaAdpcm *s, int16_t *out, size_t count);

/**
 * @param s: the state.
 * @return true when the block is full (encoder) or used up (decoder).
 */
bool imaAdpcm_blockEnd(const struct imaAdpcm *s);

#ifdef __cplusplus
}
#endif

#endif // IMA_ADPCM_H

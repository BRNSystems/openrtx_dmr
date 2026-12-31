/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FX25_H
#define FX25_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * FX.25: an AX.25 frame, flags and stuffed bits included, inside a
 * Reed-Solomon block behind a 64 bit tag (docs/specs/aprs-fec.md). A receiver
 * without it still reads the frame. All bits go out lowest first.
 */

#define FX25_TAG_BYTES 8U     ///< Tag before the block.
#define FX25_BLOCK_MAX 255U   ///< Longest block, data and parity.
#define FX25_TAG_ERRORS 8     ///< Wrong bits accepted in a tag.
#define FX25_ENCODED_MAX 264U ///< Longest output of fx25_encode().

/**
 * Compare the last 64 bits received with the tags.
 *
 * @param bits: the bits, the first one received lowest.
 * @return format number, or -ENOENT.
 */
int fx25_findTag(const uint64_t bits);

/**
 * @param format: format number of fx25_findTag().
 * @return bytes of its block, data and parity.
 */
size_t fx25_blockLength(const int format);

/**
 * Correct a received block.
 *
 * @param format: format number of fx25_findTag().
 * @param block: the bytes after the tag; corrected in place.
 * @return bytes of the block that carry the AX.25 frame, or -EBADMSG.
 */
int fx25_decode(const int format, uint8_t *block);

/**
 * Wrap an AX.25 frame, in the shortest block it fits.
 *
 * @param frame: frame as ax25_encode_ui() makes it, with both flags.
 * @param bits: bits of it.
 * @param output: filled with the tag, the block and a closing flag.
 * @param capacity: bytes of output, FX25_ENCODED_MAX is enough.
 * @return bytes written, or -EMSGSIZE for a frame too long for every block.
 */
int fx25_encode(const uint8_t *frame, const size_t bits, uint8_t *output,
                const size_t capacity);

#ifdef __cplusplus
}
#endif

#endif // FX25_H

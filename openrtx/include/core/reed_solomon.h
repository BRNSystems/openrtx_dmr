/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REED_SOLOMON_H
#define REED_SOLOMON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Reed-Solomon code over bytes, field polynomial x^8 + x^4 + x^3 + x^2 + 1
 * (0x11D), element 2: the one of FX.25, IL2P and the RS41 radiosonde. A block
 * is the data, then the parity; it may be shorter than 255 bytes. Half as many
 * wrong bytes as there is parity are corrected.
 *
 * Bytes left out of a short block count as 0. Most formats leave them out
 * before the data, where they change nothing; FX.25 between data and parity,
 * which is the gap.
 *
 * Made from the textbook description (BBC R&D White Paper WHP 031).
 */

#define RS_BLOCK_MAX 255U ///< Bytes of a block, data and parity.
#define RS_PARITY_MAX 64U ///< Parity bytes of a block.

/**
 * Compute the parity of a block.
 *
 * @param data: data bytes.
 * @param length: number of them; with the parity at most RS_BLOCK_MAX.
 * @param parity: filled with the parity.
 * @param parityLength: parity bytes, even, at most RS_PARITY_MAX.
 * @param firstRoot: exponent of the first root of the generator, 0 or 1.
 * @param gap: zeros left out after the data.
 */
void rs_encode(const uint8_t *data, const size_t length, uint8_t *parity,
               const size_t parityLength, const uint8_t firstRoot,
               const size_t gap);

/**
 * Correct a block in place.
 *
 * @param block: data, then parity; unchanged when it cannot be corrected.
 * @param length: bytes of both.
 * @param parityLength: parity bytes, even, at most RS_PARITY_MAX.
 * @param firstRoot: exponent of the first root of the generator, 0 or 1.
 * @param gap: zeros left out after the data; with them at most RS_BLOCK_MAX.
 * @return number of bytes corrected, -EINVAL for wrong lengths, -EBADMSG for
 * too many errors.
 */
int rs_decode(uint8_t *block, const size_t length, const size_t parityLength,
              const uint8_t firstRoot, const size_t gap);

#ifdef __cplusplus
}
#endif

#endif // REED_SOLOMON_H

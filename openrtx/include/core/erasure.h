/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ERASURE_H
#define ERASURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Spare pieces for data sent to many, who cannot ask for what they missed: a
 * block of count pieces is whole again from any count of its pieces and spare
 * ones. A spare piece is the sum of all pieces, each multiplied by its own
 * element of a Cauchy matrix over GF(256): every square part of such a matrix
 * can be inverted.
 */

#define ERASURE_PIECES_MAX 16 ///< Most pieces of a block.
#define ERASURE_SPARES_MAX 16 ///< Most spare pieces of a block.

/**
 * Add a piece to a spare one. Done for all pieces of the block, from a spare
 * one of zeros, it is complete.
 *
 * @param spare: spare piece.
 * @param number: which one, less than ERASURE_SPARES_MAX.
 * @param piece: piece of the block.
 * @param index: which one, less than ERASURE_PIECES_MAX.
 * @param len: bytes of a piece.
 */
void erasure_add(uint8_t *spare, const size_t number, const uint8_t *piece,
                 const size_t index, const size_t len);

/**
 * A block being received. The pieces are the caller's: count of them, one
 * after the other.
 */
struct erasureBlock {
    uint8_t *data;   ///< The pieces.
    uint16_t len;    ///< Bytes of a piece.
    uint16_t there;  ///< Bit N: place N is in use.
    uint16_t spares; ///< Bit N: spare piece N is in one of them.
    uint8_t count;   ///< Pieces of the block, 1 to ERASURE_PIECES_MAX.
    uint8_t spareOf[ERASURE_PIECES_MAX]; ///< Spare piece in a place, or NONE.
};

/**
 * Begin a block.
 *
 * @param block: filled.
 * @param data: count * len bytes.
 * @param count: pieces of the block, 1 to ERASURE_PIECES_MAX.
 * @param len: bytes of a piece.
 */
void erasure_begin(struct erasureBlock *block, uint8_t *data,
                   const size_t count, const size_t len);

/**
 * A piece was received.
 *
 * @param block: the block.
 * @param index: less than its count for a piece, from there on spare ones.
 * @param piece: len bytes.
 * @return true if there are enough: erasure_solve() can follow.
 */
bool erasure_receive(struct erasureBlock *block, const size_t index,
                     const uint8_t *piece);

/**
 * Get the missing pieces back.
 *
 * @param block: the block, enough pieces there.
 * @return false if there are not enough, then nothing is changed.
 */
bool erasure_solve(struct erasureBlock *block);

#ifdef __cplusplus
}
#endif

#endif // ERASURE_H

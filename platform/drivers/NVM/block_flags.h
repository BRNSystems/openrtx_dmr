/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BLOCK_FLAGS_H
#define BLOCK_FLAGS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Usage flags of a log of fixed-size blocks in an erased flash sector: one bit
 * per block, set when erased, cleared when the block is written, used from
 * bit 0 of word 0 upward.
 */

/**
 * Number of blocks flagged by one flag word.
 */
#define BLOCK_FLAGS_PER_WORD (32U)

/**
 * Count the used blocks: the cleared bits from bit 0 of word 0 up to the first
 * set bit. Words past the end of the array are never read, so a fully used
 * array counts words * BLOCK_FLAGS_PER_WORD blocks.
 *
 * @param flags: flag words, as read from flash.
 * @param words: number of flag words.
 * @return number of used blocks.
 */
size_t blockFlags_count(const uint32_t *flags, const size_t words);

#ifdef __cplusplus
}
#endif

#endif // BLOCK_FLAGS_H

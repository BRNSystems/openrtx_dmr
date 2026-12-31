/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FLEX_H
#define FLEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Frames of FLEX pagers, docs/specs/flex.md.
 */

#define FLEX_BLOCK_WORDS 8U ///< Words of a phase that are interleaved.
#define FLEX_BLOCKS 11U     ///< Blocks in a frame.
#define FLEX_WORDS (FLEX_BLOCKS * FLEX_BLOCK_WORDS) ///< Of a phase.
#define FLEX_TEXT_SIZE 68U         ///< Text of a page and a NUL.
#define FLEX_WORD_BAD 0x80000000UL ///< A word that could not be corrected.

#define FLEX_CAPCODE_MAX 4292874238UL ///< Highest that is read.

/**
 * Pagers whose pages are received, settings_t.pagerRx.
 */
enum pagerRx {
    PAGER_RX_BOTH = 0, ///< POCSAG and FLEX.
    PAGER_RX_POCSAG,   ///< POCSAG only.
    PAGER_RX_FLEX,     ///< FLEX only.
    PAGER_RX_NUM,      ///< Number of choices, not a choice.
};

/**
 * What a page is, as its vector says.
 */
enum flexType {
    FLEX_SECURE = 0,
    FLEX_INSTRUCTION,
    FLEX_SHORT, ///< Three digits, or only a tone.
    FLEX_NUMERIC,
    FLEX_NUMERIC_SPECIAL,
    FLEX_ALPHANUMERIC,
    FLEX_BINARY,
    FLEX_NUMERIC_NUMBERED,
};

/**
 * A page, or a part of a long one.
 */
struct flexPage {
    uint32_t capcode;          ///< Whom it is for.
    uint8_t type;              ///< enum flexType.
    char text[FLEX_TEXT_SIZE]; ///< With "..." where more came or follows.
};

/**
 * Place in a phase while its pages are read. All zeros to start.
 */
struct flexCursor {
    uint8_t address; ///< Next address word, 0 at the start.
    uint8_t skip;    ///< Characters of the page at it that were read.
};

/**
 * Correct a word as received.
 *
 * @param word: as received, its first bit lowest. Replaced by its 21 bits of
 * information, the first one lowest, or by FLEX_WORD_BAD.
 * @return wrong bits, 0 to 2, -EBADMSG if there are more.
 */
int flex_correct(uint32_t *word);

/**
 * Check a word of the kind that has a sum in its first four bits: the frame
 * information, the block information and the vectors.
 *
 * @param word: as flex_correct() gives it.
 * @return true if it is right.
 */
bool flex_sumRight(const uint32_t word);

/**
 * Read the next page of a phase.
 *
 * @param words: the FLEX_WORDS words of the phase, as flex_correct() gives
 * them.
 * @param cursor: moved on.
 * @param page: filled with the page.
 * @return false if there is no other.
 */
bool flex_nextPage(const uint32_t *words, struct flexCursor *cursor,
                   struct flexPage *page);

#ifdef __cplusplus
}
#endif

#endif // FLEX_H

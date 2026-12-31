/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BCH31_H
#define BCH31_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The code of the words of pagers, POCSAG and FLEX: BCH (31, 21) with the
 * generator x^10 + x^9 + x^8 + x^6 + x^5 + x^3 + 1 and a bit of even parity
 * after it. It corrects two wrong bits and finds three.
 */

/**
 * Correct a word.
 *
 * @param word: the word, its first bit on the air highest and the parity bit
 * lowest; unchanged if it cannot be corrected.
 * @return wrong bits, 0 to 2, -EBADMSG if there are more.
 */
int bch31_correct(uint32_t *word);

#ifdef __cplusplus
}
#endif

#endif // BCH31_H

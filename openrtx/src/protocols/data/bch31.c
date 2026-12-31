/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/bch31.h"

#include <errno.h>
#include <stddef.h>

#define GENERATOR 0x769U ///< x^10 + x^9 + x^8 + x^6 + x^5 + x^3 + 1.
#define PARITY_BITS 10U  ///< Of the code, without the even parity.
#define CODE_BITS 31U    ///< Of the code, without it.

/*
 * Multiply by x, modulo the generator.
 */
static uint32_t timesX(const uint32_t value)
{
    const uint32_t next = value << 1;
    return (next & (1U << PARITY_BITS)) ? (next ^ GENERATOR) : next;
}

int bch31_correct(uint32_t *word)
{
    uint32_t rest = 0;
    uint32_t odd = *word;

    for (size_t bit = CODE_BITS; bit > 0U; bit--)
        rest = timesX(rest) ^ ((*word >> bit) & 1U);
    for (size_t shift = 16; shift > 0U; shift /= 2U)
        odd ^= odd >> shift;
    odd &= 1U;

    // Only the parity bit can be wrong
    if (rest == 0U) {
        *word ^= odd;
        return (int)odd;
    }

    uint32_t one = 1;
    for (size_t bit = 1; bit <= CODE_BITS; bit++) {
        if (rest == one) {
            // An even number of wrong bits: the parity bit is the other
            *word ^= (1UL << bit) | (odd ^ 1U);
            return odd ? 1 : 2;
        }

        uint32_t two = one;
        for (size_t other = bit + 1U; !odd && (other <= CODE_BITS); other++) {
            two = timesX(two);
            if (rest == (one ^ two)) {
                *word ^= (1UL << bit) | (1UL << other);
                return 2;
            }
        }
        one = timesX(one);
    }

    return -EBADMSG;
}

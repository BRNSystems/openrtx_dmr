/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/erasure.h"
#include <string.h>

#define NONE 0xFF       ///< In spareOf: the piece itself.
#define POLYNOMIAL 0x1D ///< x^8 + x^4 + x^3 + x^2 + 1, without x^8.

static uint8_t multiply(uint8_t a, uint8_t b)
{
    uint8_t product = 0;

    for (; b != 0; b >>= 1) {
        if (b & 1)
            product ^= a;
        a = (a << 1) ^ ((a & 0x80) ? POLYNOMIAL : 0);
    }

    return product;
}

/*
 * The inverse is the 254th power: a^255 = 1 for all but 0.
 */
static uint8_t invert(const uint8_t a)
{
    uint8_t power = a;
    uint8_t result = 1;

    for (int i = 0; i < 7; i++) {
        power = multiply(power, power);
        result = multiply(result, power);
    }

    return result;
}

/*
 * Element of the matrix: 1 / (x + y), all x and y different.
 */
static uint8_t element(const size_t spare, const size_t index)
{
    return invert((ERASURE_PIECES_MAX + spare) ^ index);
}

/*
 * to += from * factor. A table of the products of each half of a byte.
 */
static void addScaled(uint8_t *to, const uint8_t *from, const uint8_t factor,
                      const size_t len)
{
    uint8_t low[16];
    uint8_t high[16];

    for (uint8_t i = 0; i < 16; i++) {
        low[i] = multiply(factor, i);
        high[i] = multiply(factor, i << 4);
    }

    for (size_t i = 0; i < len; i++)
        to[i] ^= low[from[i] & 0x0F] ^ high[from[i] >> 4];
}

static void scale(uint8_t *piece, const uint8_t factor, const size_t len)
{
    for (size_t i = 0; i < len; i++)
        piece[i] = multiply(piece[i], factor);
}

void erasure_add(uint8_t *spare, const size_t number, const uint8_t *piece,
                 const size_t index, const size_t len)
{
    addScaled(spare, piece, element(number, index), len);
}

void erasure_begin(struct erasureBlock *block, uint8_t *data,
                   const size_t count, const size_t len)
{
    block->data = data;
    block->len = len;
    block->there = 0;
    block->spares = 0;
    block->count = count;
    memset(block->spareOf, NONE, sizeof(block->spareOf));
}

static uint8_t *place(const struct erasureBlock *block, const size_t index)
{
    return block->data + (index * block->len);
}

static bool enough(const struct erasureBlock *block)
{
    return block->there == ((1UL << block->count) - 1);
}

/*
 * A place that is free, count if none is.
 */
static size_t freePlace(const struct erasureBlock *block)
{
    size_t i = 0;
    while ((i < block->count) && ((block->there >> i) & 1))
        i++;
    return i;
}

bool erasure_receive(struct erasureBlock *block, const size_t index,
                     const uint8_t *piece)
{
    const size_t spare = index - block->count;
    size_t to = index;

    if (enough(block))
        return true;

    if (index < block->count) {
        const bool used = (block->there >> index) & 1;
        if (used && (block->spareOf[index] == NONE))
            return false;

        // A spare piece in its place moves
        if (used) {
            to = freePlace(block);
            memcpy(place(block, to), place(block, index), block->len);
            block->spareOf[to] = block->spareOf[index];
            block->there |= 1U << to;
            to = index;
        }
        block->spareOf[to] = NONE;
    } else {
        if ((spare >= ERASURE_SPARES_MAX) || ((block->spares >> spare) & 1))
            return false;

        to = freePlace(block);
        block->spareOf[to] = spare;
        block->spares |= 1U << spare;
    }

    memcpy(place(block, to), piece, block->len);
    block->there |= 1U << to;
    return enough(block);
}

bool erasure_solve(struct erasureBlock *block)
{
    uint8_t lost[ERASURE_PIECES_MAX];
    size_t count = 0;

    if (enough(block) == false)
        return false;

    for (size_t i = 0; i < block->count; i++) {
        if (block->spareOf[i] != NONE)
            lost[count++] = i;
    }

    // Leave only the lost pieces in the sums
    for (size_t r = 0; r < count; r++) {
        for (size_t i = 0; i < block->count; i++) {
            if (block->spareOf[i] == NONE)
                erasure_add(place(block, lost[r]), block->spareOf[lost[r]],
                            place(block, i), i, block->len);
        }
    }

    // Gauss-Jordan. Each leading part of the matrix can be inverted, so no
    // pivot is 0.
    uint8_t matrix[ERASURE_PIECES_MAX][ERASURE_PIECES_MAX];
    for (size_t r = 0; r < count; r++) {
        for (size_t c = 0; c < count; c++)
            matrix[r][c] = element(block->spareOf[lost[r]], lost[c]);
    }

    for (size_t p = 0; p < count; p++) {
        const uint8_t factor = invert(matrix[p][p]);
        scale(matrix[p], factor, count);
        scale(place(block, lost[p]), factor, block->len);

        for (size_t r = 0; r < count; r++) {
            const uint8_t times = matrix[r][p];
            if ((r == p) || (times == 0))
                continue;
            addScaled(matrix[r], matrix[p], times, count);
            addScaled(place(block, lost[r]), place(block, lost[p]), times,
                      block->len);
        }
    }

    for (size_t i = 0; i < count; i++)
        block->spareOf[lost[i]] = NONE;

    return true;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/pack.h"
#include <errno.h>
#include <stdbool.h>

/**
 * A byte of flags goes before each eight items, the highest bit for the first
 * one: 0 for a byte as it is, 1 for a copy of earlier ones. A copy is 16 bits,
 * big endian: how far back less one, and how many less COPY_MIN.
 */
enum packFormat {
    ITEMS = 8,
    LENGTH_BITS = 7,
    COPY_BYTES = 2,
    COPY_MIN = 3, ///< Shorter copies save nothing.
    COPY_MAX = COPY_MIN + (1 << LENGTH_BITS) - 1,
};

/*
 * Find the longest earlier piece equal to what follows pos.
 *
 * @return its length, less than COPY_MIN if there is none of use.
 */
static size_t findCopy(const uint8_t *in, const size_t len, const size_t pos,
                       size_t *back)
{
    const size_t left = len - pos;
    const size_t most = (left < COPY_MAX) ? left : COPY_MAX;
    size_t best = 0;

    for (size_t start = 0; (start < pos) && (best < most); start++) {
        size_t n = 0;
        while ((n < most) && (in[start + n] == in[pos + n]))
            n++;

        if (n > best) {
            best = n;
            *back = pos - start;
        }
    }

    return best;
}

size_t pack_compress(const uint8_t *in, const size_t len, uint8_t *out,
                     const size_t size)
{
    size_t used = 0;
    size_t flags = 0;
    size_t item = 0;
    size_t pos = 0;

    if (len > PACK_INPUT_MAX)
        return 0;

    while (pos < len) {
        // The most an item takes, with a new byte of flags
        if ((used + 1 + COPY_BYTES) > size)
            return 0;

        if ((item % ITEMS) == 0) {
            flags = used;
            out[used++] = 0;
        }

        size_t back = 0;
        const size_t n = findCopy(in, len, pos, &back);
        if (n >= COPY_MIN) {
            const uint16_t copy = ((back - 1) << LENGTH_BITS) | (n - COPY_MIN);
            out[flags] |= 0x80 >> (item % ITEMS);
            out[used++] = copy >> 8;
            out[used++] = copy & 0xFF;
            pos += n;
        } else {
            out[used++] = in[pos++];
        }

        item++;
    }

    return used;
}

ssize_t pack_expand(const uint8_t *in, const size_t len, uint8_t *out,
                    const size_t size)
{
    size_t used = 0;
    size_t pos = 0;
    size_t item = 0;
    uint8_t flags = 0;

    while (pos < len) {
        if ((item % ITEMS) == 0) {
            flags = in[pos++];
            if (pos >= len)
                return -EINVAL;
        }

        const bool isCopy = (flags & (0x80 >> (item % ITEMS))) != 0;
        item++;
        if (isCopy == false) {
            if (used >= size)
                return -EINVAL;
            out[used++] = in[pos++];
            continue;
        }

        if ((pos + COPY_BYTES) > len)
            return -EINVAL;

        const uint16_t copy = (in[pos] << 8) | in[pos + 1];
        const size_t back = (copy >> LENGTH_BITS) + 1U;
        const size_t n = (copy & ((1U << LENGTH_BITS) - 1U)) + COPY_MIN;
        pos += COPY_BYTES;
        if ((back > used) || (n > (size - used)))
            return -EINVAL;

        // Byte by byte: a copy may reach into itself
        for (size_t i = 0; i < n; i++, used++)
            out[used] = out[used - back];
    }

    return (ssize_t)used;
}

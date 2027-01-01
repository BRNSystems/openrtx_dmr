/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/lzpack.h"
#include <errno.h>
#include <stdbool.h>

/*
 * Groups of eight items after a byte with a bit for each, the lowest first: 0
 * is a byte, 1 a copy of two bytes, its distance - 1 in the low 11 bits and its
 * length - COPY_MIN above.
 */
#define GROUP 8
#define COPY_BYTES 2
#define COPY_MIN 3
#define COPY_MAX 34
#define DISTANCE_BITS 11

/*
 * The longest copy for the bytes at pos.
 */
static size_t findCopy(const uint8_t *buf, const size_t pos, const size_t end,
                       size_t *distance)
{
    const size_t left = end - pos;
    const size_t most = (left < COPY_MAX) ? left : COPY_MAX;
    const size_t reach = (pos < LZPACK_WINDOW) ? pos : LZPACK_WINDOW;
    size_t best = 0;

    for (size_t d = 1; (d <= reach) && (best < most); d++) {
        const uint8_t *from = buf + pos - d;
        size_t len = 0;

        while ((len < most) && (from[len] == buf[pos + len]))
            len++;
        if (len > best) {
            best = len;
            *distance = d;
        }
    }

    return best;
}

size_t lzpack_pack(const uint8_t *buf, const size_t start, const size_t end,
                   uint8_t *out, const size_t outSize, size_t *outLen)
{
    size_t pos = start;
    size_t n = 0;
    size_t flags = 0;

    for (unsigned item = 0; pos < end; item = (item + 1) % GROUP) {
        size_t distance = 0;
        const size_t len = findCopy(buf, pos, end, &distance);
        const bool copy = len >= COPY_MIN;
        const size_t need = (copy ? COPY_BYTES : 1U) + ((item == 0) ? 1U : 0U);

        if ((n + need) > outSize)
            break;

        if (item == 0) {
            flags = n++;
            out[flags] = 0;
        }
        if (copy) {
            const unsigned word = (unsigned)(distance - 1)
                                | ((unsigned)(len - COPY_MIN) << DISTANCE_BITS);
            out[flags] |= (uint8_t)(1U << item);
            out[n++] = (uint8_t)word;
            out[n++] = (uint8_t)(word >> 8);
            pos += len;
        } else {
            out[n++] = buf[pos++];
        }
    }

    *outLen = n;
    return pos - start;
}

ssize_t lzpack_unpack(const uint8_t *in, const size_t inLen, uint8_t *buf,
                      const size_t start, const size_t size)
{
    size_t pos = start;
    size_t n = 0;

    while (n < inLen) {
        uint8_t flags = in[n++];

        for (unsigned item = 0; (item < GROUP) && (n < inLen); item++) {
            size_t distance = 0;
            size_t len = 1;

            if ((flags & 1U) != 0) {
                if ((n + COPY_BYTES) > inLen)
                    return -EBADMSG;
                const unsigned word = in[n] | ((unsigned)in[n + 1] << 8);
                n += COPY_BYTES;
                distance = (word & ((1U << DISTANCE_BITS) - 1U)) + 1U;
                len = (word >> DISTANCE_BITS) + COPY_MIN;
            }
            if (((pos + len) > size) || (distance > pos))
                return -EBADMSG;

            if (distance == 0)
                buf[pos++] = in[n++];
            for (; (distance != 0) && (len > 0); len--, pos++)
                buf[pos] = buf[pos - distance];
            flags >>= 1;
        }
    }

    return (ssize_t)(pos - start);
}

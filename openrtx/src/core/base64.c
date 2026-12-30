/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/base64.h"
#include <errno.h>
#include <string.h>

static const char B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t base64_encode(const uint8_t *data, const size_t len, char *out)
{
    size_t n = 0;

    for (size_t i = 0; i < len; i += 3) {
        const size_t left = len - i;
        uint32_t v = (uint32_t)data[i] << 16;
        if (left > 1)
            v |= (uint32_t)data[i + 1] << 8;
        if (left > 2)
            v |= data[i + 2];

        out[n++] = B64[(v >> 18) & 0x3F];
        out[n++] = B64[(v >> 12) & 0x3F];
        if (left > 1)
            out[n++] = B64[(v >> 6) & 0x3F];
        if (left > 2)
            out[n++] = B64[v & 0x3F];
    }

    out[n] = '\0';
    return n;
}

int base64_decode(const char *text, uint8_t *out, const size_t capacity)
{
    uint32_t v = 0;
    size_t bits = 0;
    size_t n = 0;

    for (const char *c = text; *c != '\0'; c++) {
        const char *p = memchr(B64, *c, sizeof(B64) - 1U);
        if (p == NULL)
            return -EINVAL;

        v = (v << 6) | (uint32_t)(p - B64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= capacity)
                return -EINVAL;
            out[n++] = v >> bits;
            v &= (1U << bits) - 1U;
        }
    }

    // Leftover bits of a valid text are zero and under one symbol
    return ((bits < 6) && (v == 0U)) ? (int)n : -EINVAL;
}

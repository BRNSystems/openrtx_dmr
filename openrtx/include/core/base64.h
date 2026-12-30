/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BASE64_H
#define BASE64_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Characters of len bytes in base64 without padding, and a NUL.
 */
#define BASE64_SIZE(len) (((((len) * 4) + 2) / 3) + 1)

/**
 * Write bytes in base64, without padding.
 *
 * @param data: the bytes.
 * @param len: their number.
 * @param out: receives the text, BASE64_SIZE(len) bytes, NUL terminated.
 * @return characters written, without the NUL.
 */
size_t base64_encode(const uint8_t *data, const size_t len, char *out);

/**
 * Read base64 without padding.
 *
 * @param text: the text, NUL terminated.
 * @param out: receives the bytes.
 * @param capacity: room in out.
 * @return bytes written, or -EINVAL for a text that is not base64 or too
 * long.
 */
int base64_decode(const char *text, uint8_t *out, const size_t capacity);

#ifdef __cplusplus
}
#endif

#endif // BASE64_H

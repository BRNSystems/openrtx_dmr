/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PACK_H
#define PACK_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compression of short pieces of data, a packet at a time: bytes that were
 * there before are replaced by where and how many. It needs no memory but the
 * two buffers. Format in docs/specs/ip-over-m17.md.
 */

#define PACK_INPUT_MAX 512 ///< Longest piece of data.

/**
 * Compress data.
 *
 * @param in: the data.
 * @param len: its length, up to PACK_INPUT_MAX.
 * @param out: filled, not in the data.
 * @param size: size of out.
 * @return bytes written, 0 if the result does not fit or the data is too long.
 */
size_t pack_compress(const uint8_t *in, const size_t len, uint8_t *out,
                     const size_t size);

/**
 * Undo pack_compress(). The data may come from anywhere.
 *
 * @param in: compressed data.
 * @param len: its length.
 * @param out: filled, not in the data.
 * @param size: size of out.
 * @return bytes written, or -EINVAL if the data is damaged or does not fit.
 */
ssize_t pack_expand(const uint8_t *in, const size_t len, uint8_t *out,
                    const size_t size);

#ifdef __cplusplus
}
#endif

#endif // PACK_H

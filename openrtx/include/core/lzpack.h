/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LZPACK_H
#define LZPACK_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Small compression for the packets of a file transfer,
 * docs/specs/file-transfer.md: bytes, and copies of bytes that came before.
 * Both sides keep the last LZPACK_WINDOW bytes in front of the new ones, in one
 * buffer, and give positions in it.
 */

#define LZPACK_WINDOW 2048 ///< Farthest a copy reaches back.
#define LZPACK_BLOCK 2048  ///< Most bytes in one packet of a transfer.
#define LZPACK_BUFFER (LZPACK_WINDOW + LZPACK_BLOCK) ///< Bytes of a buffer.

/**
 * Pack as many bytes as fit.
 *
 * @param buf: the buffer.
 * @param start: position of the first byte to pack; those before it are known
 * to the other side.
 * @param end: position after the last byte.
 * @param out: destination.
 * @param outSize: its bytes.
 * @param outLen: set to the bytes written.
 * @return the bytes of buf packed.
 */
size_t lzpack_pack(const uint8_t *buf, const size_t start, const size_t end,
                   uint8_t *out, const size_t outSize, size_t *outLen);

/**
 * Unpack.
 *
 * @param in: what lzpack_pack() wrote.
 * @param inLen: its bytes.
 * @param buf: the buffer.
 * @param start: position after the bytes known.
 * @param size: bytes of buf.
 * @return the bytes unpacked, or -EBADMSG if it makes no sense.
 */
ssize_t lzpack_unpack(const uint8_t *in, const size_t inLen, uint8_t *buf,
                      const size_t start, const size_t size);

#ifdef __cplusplus
}
#endif

#endif // LZPACK_H

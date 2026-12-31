/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHA256_H
#define SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * SHA-256 (FIPS 180-4) and HMAC-SHA-256 (RFC 2104). No heap; about 250
 * bytes of stack.
 */

#define SHA256_BYTES 32       ///< A digest.
#define SHA256_BLOCK_BYTES 64

/**
 * A hash being computed.
 */
struct sha256 {
    uint32_t state[SHA256_BYTES / 4];
    uint32_t len;                      ///< Bytes taken: up to 512 MB.
    uint8_t block[SHA256_BLOCK_BYTES]; ///< The bytes of a block not full.
};

/**
 * An HMAC being computed.
 */
struct hmacSha256 {
    struct sha256 hash;
    uint8_t outer[SHA256_BLOCK_BYTES]; ///< Key block of the outer hash.
};

/**
 * Start a hash.
 *
 * @param ctx: the hash.
 */
void sha256_init(struct sha256 *ctx);

/**
 * Take more bytes.
 *
 * @param ctx: the hash.
 * @param data: the bytes.
 * @param len: their number.
 */
void sha256_update(struct sha256 *ctx, const void *data, const size_t len);

/**
 * End a hash.
 *
 * @param ctx: the hash, not to be used further.
 * @param digest: SHA256_BYTES bytes, filled.
 */
void sha256_final(struct sha256 *ctx, uint8_t *digest);

/**
 * Start an HMAC.
 *
 * @param ctx: the HMAC.
 * @param key: the key.
 * @param len: its length; longer than a block, it is hashed first.
 */
void hmacSha256_init(struct hmacSha256 *ctx, const void *key, const size_t len);

/**
 * Take more bytes.
 *
 * @param ctx: the HMAC.
 * @param data: the bytes.
 * @param len: their number.
 */
void hmacSha256_update(struct hmacSha256 *ctx, const void *data,
                       const size_t len);

/**
 * End an HMAC.
 *
 * @param ctx: the HMAC, not to be used further.
 * @param mac: SHA256_BYTES bytes, filled.
 */
void hmacSha256_final(struct hmacSha256 *ctx, uint8_t *mac);

/**
 * Compare secrets in a time that tells nothing about where they differ.
 *
 * @param a, b: what to compare.
 * @param len: bytes of each.
 * @return true if they are the same.
 */
bool sha256_same(const void *a, const void *b, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // SHA256_H

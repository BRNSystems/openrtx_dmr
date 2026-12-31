/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHA1_H
#define SHA1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * SHA-1 (FIPS 180-4) and HMAC-SHA-1 (RFC 2104). Only for what demands them,
 * as one-time codes: SHA-1 is no longer good for signatures.
 */

#define SHA1_SIZE 20U  ///< Bytes of a digest.
#define SHA1_BLOCK 64U ///< Bytes of a block.

/**
 * A digest being calculated.
 */
struct sha1 {
    uint64_t length;           ///< Bytes taken.
    uint32_t state[5];         ///< The hash value.
    uint8_t block[SHA1_BLOCK]; ///< The block being filled.
};

/**
 * Begin a digest.
 */
void sha1_init(struct sha1 *ctx);

/**
 * Add data to it.
 */
void sha1_update(struct sha1 *ctx, const uint8_t *data, const size_t length);

/**
 * End it.
 *
 * @param digest: SHA1_SIZE bytes.
 */
void sha1_final(struct sha1 *ctx, uint8_t *digest);

/**
 * HMAC-SHA-1 of a message.
 *
 * @param key: the key.
 * @param keyLength: its bytes, any number.
 * @param data: the message.
 * @param length: its bytes.
 * @param mac: SHA1_SIZE bytes for the result.
 */
void sha1_hmac(const uint8_t *key, const size_t keyLength, const uint8_t *data,
               const size_t length, uint8_t *mac);

#ifdef __cplusplus
}
#endif

#endif // SHA1_H

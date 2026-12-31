/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AES256_H
#define AES256_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * AES-256 (FIPS 197), and CCM with it (NIST SP 800-38C): text encrypted and
 * proven. No heap, no tables: the time does not depend on key or data.
 */

#define AES256_KEY_BYTES 32
#define AES256_BLOCK_BYTES 16
#define AES256_NONCE_BYTES 13 ///< Of CCM, with messages up to 65535 bytes.

/**
 * A key, expanded.
 */
struct aes256 {
    uint32_t round[60]; ///< Little endian words.
};

/**
 * Expand a key.
 *
 * @param aes: filled.
 * @param key: AES256_KEY_BYTES bytes.
 */
void aes256_init(struct aes256 *aes, const uint8_t *key);

/**
 * Encrypt a block.
 *
 * @param aes: the key.
 * @param block: AES256_BLOCK_BYTES bytes, encrypted in place.
 */
void aes256_encrypt(const struct aes256 *aes, uint8_t *block);

/**
 * What CCM works on.
 */
struct aesCcm {
    const struct aes256 *aes;
    const uint8_t *nonce; ///< AES256_NONCE_BYTES bytes, never twice with a key.
    const uint8_t *extra; ///< Proven, not encrypted.
    size_t extraLen;      ///< Up to 65279.
    size_t tagLen;        ///< 4 to 16, even.
};

/**
 * Encrypt.
 *
 * @param ccm: key, nonce and extra data.
 * @param data: the text, encrypted in place.
 * @param len: its bytes, up to 65535.
 * @param tag: tagLen bytes, filled.
 */
void aesCcm_seal(const struct aesCcm *ccm, uint8_t *data, const size_t len,
                 uint8_t *tag);

/**
 * Decrypt and check.
 *
 * @param ccm: as for aesCcm_seal().
 * @param data: decrypted in place; zeroed if it is not right.
 * @param len: its bytes.
 * @param tag: tagLen bytes.
 * @return 0, or -EBADMSG for another key, nonce, text or extra data.
 */
int aesCcm_open(const struct aesCcm *ccm, uint8_t *data, const size_t len,
                const uint8_t *tag);

/**
 * Zero memory that held a secret; not left out by the compiler.
 *
 * @param data: the memory.
 * @param len: its bytes.
 */
void aes256_wipe(void *data, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // AES256_H

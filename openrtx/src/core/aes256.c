/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aes256.h"
#include "core/sha256.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define KEY_WORDS 8
#define ROUNDS 14
#define EACH 0x01010101U ///< A one in each byte.
#define POLYNOMIAL 0x1B  ///< x^8 + x^4 + x^3 + x + 1, FIPS 197, 4.2.
#define COUNTER_BYTES 2  ///< q of SP 800-38C.
#define FLAG_EXTRA 0x40

/*
 * The bytes of a word are worked on side by side.
 */

/*
 * Times x, FIPS 197, 4.2.1.
 */
static uint32_t timesX(const uint32_t a)
{
    return ((a & (0x7FU * EACH)) << 1) ^ (((a >> 7) & EACH) * POLYNOMIAL);
}

static uint32_t multiply(uint32_t a, uint32_t b)
{
    uint32_t product = 0;

    for (size_t i = 0; i < 8; i++) {
        product ^= a & ((b & EACH) * 0xFFU);
        b = (b >> 1) & (0x7FU * EACH);
        a = timesX(a);
    }

    return product;
}

static uint32_t rotateBits(const uint32_t a, const uint8_t n)
{
    const uint32_t low = (0xFFU >> (8 - n)) * EACH;

    return ((a << n) & ~low) | ((a >> (8 - n)) & low);
}

/*
 * The S-box, FIPS 197, 5.1.1: the inverse, which is the power 254, then the
 * affine transformation.
 */
static uint32_t substitute(const uint32_t a)
{
    const uint32_t a2 = multiply(a, a);
    const uint32_t a3 = multiply(a2, a);
    const uint32_t a6 = multiply(a3, a3);
    const uint32_t a12 = multiply(a6, a6);
    uint32_t power = multiply(a12, a3); // 15

    for (size_t i = 0; i < 4; i++)
        power = multiply(power, power); // 240
    power = multiply(multiply(power, a12), a2);

    return power ^ rotateBits(power, 1) ^ rotateBits(power, 2)
         ^ rotateBits(power, 3) ^ rotateBits(power, 4) ^ (0x63U * EACH);
}

static uint32_t rotateBytes(const uint32_t a, const uint8_t n)
{
    return (a >> (8 * n)) | (a << (32 - (8 * n)));
}

void aes256_init(struct aes256 *aes, const uint8_t *key)
{
    uint32_t *w = aes->round;
    uint32_t constant = 1;

    // FIPS 197, 5.2
    for (size_t i = 0; i < KEY_WORDS; i++)
        w[i] = getLe32(key + (4 * i));
    for (size_t i = KEY_WORDS; i < ARRAY_SIZE(aes->round); i++) {
        uint32_t word = w[i - 1];
        if ((i % KEY_WORDS) == 0) {
            word = substitute(rotateBytes(word, 1)) ^ constant;
            constant = timesX(constant);
        } else if ((i % KEY_WORDS) == 4) {
            word = substitute(word);
        }
        w[i] = w[i - KEY_WORDS] ^ word;
    }
}

/*
 * ShiftRows, FIPS 197, 5.1.2, with a column in each word.
 */
static void shiftRows(uint32_t *s)
{
    uint32_t out[4];

    for (size_t c = 0; c < 4; c++)
        out[c] = (s[c] & 0xFFU) | (s[(c + 1) % 4] & 0xFF00U)
               | (s[(c + 2) % 4] & 0xFF0000U) | (s[(c + 3) % 4] & 0xFF000000U);
    memcpy(s, out, sizeof(out));
}

static uint32_t mixColumn(const uint32_t a)
{
    const uint32_t next = rotateBytes(a, 1);

    return timesX(a ^ next) ^ next ^ rotateBytes(a, 2) ^ rotateBytes(a, 3);
}

void aes256_encrypt(const struct aes256 *aes, uint8_t *block)
{
    const uint32_t *key = aes->round;
    uint32_t s[4];

    for (size_t c = 0; c < 4; c++)
        s[c] = getLe32(block + (4 * c)) ^ *key++;

    for (size_t round = 1; round <= ROUNDS; round++) {
        for (size_t c = 0; c < 4; c++)
            s[c] = substitute(s[c]);
        shiftRows(s);
        for (size_t c = 0; c < 4; c++)
            s[c] = ((round < ROUNDS) ? mixColumn(s[c]) : s[c]) ^ *key++;
    }

    for (size_t c = 0; c < 4; c++)
        putLe32(block + (4 * c), s[c]);
}

/*
 * Add bytes to the CBC-MAC, padded with zeros to whole blocks.
 *
 * @param at: bytes already in the first block.
 */
static void addToMac(const struct aesCcm *ccm, uint8_t *mac,
                     const uint8_t *data, const size_t len, size_t at)
{
    for (size_t i = 0; i < len; i++) {
        mac[at++] ^= data[i];
        if (at < AES256_BLOCK_BYTES)
            continue;
        aes256_encrypt(ccm->aes, mac);
        at = 0;
    }
    if (at != 0)
        aes256_encrypt(ccm->aes, mac);
}

/*
 * The counter block i, encrypted: SP 800-38C, A.3.
 */
static void keyStream(const struct aesCcm *ccm, const uint16_t i, uint8_t *out)
{
    out[0] = COUNTER_BYTES - 1;
    memcpy(out + 1, ccm->nonce, AES256_NONCE_BYTES);
    putBe16(out + 1 + AES256_NONCE_BYTES, i);
    aes256_encrypt(ccm->aes, out);
}

static void encryptData(const struct aesCcm *ccm, uint8_t *data,
                        const size_t len)
{
    uint8_t stream[AES256_BLOCK_BYTES];

    for (size_t i = 0; i < len; i++) {
        if ((i % AES256_BLOCK_BYTES) == 0)
            keyStream(ccm, (i / AES256_BLOCK_BYTES) + 1, stream);
        data[i] ^= stream[i % AES256_BLOCK_BYTES];
    }
}

/*
 * The tag of a text not encrypted: SP 800-38C, A.2 and 6.1.
 */
static void makeTag(const struct aesCcm *ccm, const uint8_t *data,
                    const size_t len, uint8_t *tag)
{
    uint8_t mac[AES256_BLOCK_BYTES];
    uint8_t stream[AES256_BLOCK_BYTES];

    mac[0] = (((ccm->tagLen - 2) / 2) << 3) | (COUNTER_BYTES - 1);
    if (ccm->extraLen != 0)
        mac[0] |= FLAG_EXTRA;
    memcpy(mac + 1, ccm->nonce, AES256_NONCE_BYTES);
    putBe16(mac + 1 + AES256_NONCE_BYTES, len);
    aes256_encrypt(ccm->aes, mac);

    if (ccm->extraLen != 0) {
        mac[0] ^= ccm->extraLen >> 8;
        mac[1] ^= ccm->extraLen & 0xFF;
        addToMac(ccm, mac, ccm->extra, ccm->extraLen, 2);
    }
    addToMac(ccm, mac, data, len, 0);

    keyStream(ccm, 0, stream);
    for (size_t i = 0; i < ccm->tagLen; i++)
        tag[i] = mac[i] ^ stream[i];
}

void aesCcm_seal(const struct aesCcm *ccm, uint8_t *data, const size_t len,
                 uint8_t *tag)
{
    makeTag(ccm, data, len, tag);
    encryptData(ccm, data, len);
}

int aesCcm_open(const struct aesCcm *ccm, uint8_t *data, const size_t len,
                const uint8_t *tag)
{
    uint8_t right[AES256_BLOCK_BYTES];

    encryptData(ccm, data, len);
    makeTag(ccm, data, len, right);
    if (sha256_same(right, tag, ccm->tagLen))
        return 0;

    aes256_wipe(data, len);
    return -EBADMSG;
}

void aes256_wipe(void *data, const size_t len)
{
    memset(data, 0, len);
    // The compiler has to believe that someone reads it
    __asm__ volatile("" : : "r"(data) : "memory");
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sha1.h"
#include <string.h>

#define ROUNDS 80U
#define LENGTH_OFS (SHA1_BLOCK - 8U) ///< Of the length in the last block.
#define PAD_START 0x80
#define HMAC_INNER 0x36
#define HMAC_OUTER 0x5C

static uint32_t rotate(const uint32_t value, const unsigned int bits)
{
    return (value << bits) | (value >> (32U - bits));
}

/*
 * The function and constant of a round, FIPS 180-4, 4.1.1 and 4.2.1.
 */
static uint32_t mix(const size_t round, const uint32_t b, const uint32_t c,
                    const uint32_t d)
{
    if (round < 20U)
        return ((b & c) ^ (~b & d)) + 0x5A827999U;
    if (round < 40U)
        return (b ^ c ^ d) + 0x6ED9EBA1U;
    if (round < 60U)
        return ((b & c) ^ (b & d) ^ (c & d)) + 0x8F1BBCDCU;
    return (b ^ c ^ d) + 0xCA62C1D6U;
}

/*
 * One block, 6.1.3: the schedule in 16 words instead of 80.
 */
static void takeBlock(struct sha1 *ctx)
{
    uint32_t w[16];
    uint32_t a = ctx->state[0];
    uint32_t b = ctx->state[1];
    uint32_t c = ctx->state[2];
    uint32_t d = ctx->state[3];
    uint32_t e = ctx->state[4];

    for (size_t i = 0; i < 16U; i++) {
        const uint8_t *in = &ctx->block[4U * i];
        w[i] = ((uint32_t)in[0] << 24) | ((uint32_t)in[1] << 16)
             | ((uint32_t)in[2] << 8) | in[3];
    }

    for (size_t i = 0; i < ROUNDS; i++) {
        uint32_t *word = &w[i % 16U];
        if (i >= 16U)
            *word = rotate(w[(i + 13U) % 16U] ^ w[(i + 8U) % 16U]
                               ^ w[(i + 2U) % 16U] ^ *word,
                           1);

        const uint32_t next = rotate(a, 5) + mix(i, b, c, d) + e + *word;
        e = d;
        d = c;
        c = rotate(b, 30);
        b = a;
        a = next;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
}

void sha1_init(struct sha1 *ctx)
{
    static const uint32_t START[] = {
        0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U, 0xC3D2E1F0U,
    };

    ctx->length = 0;
    memcpy(ctx->state, START, sizeof(ctx->state));
}

void sha1_update(struct sha1 *ctx, const uint8_t *data, const size_t length)
{
    for (size_t i = 0; i < length; i++) {
        ctx->block[ctx->length % SHA1_BLOCK] = data[i];
        ctx->length++;
        if ((ctx->length % SHA1_BLOCK) == 0)
            takeBlock(ctx);
    }
}

void sha1_final(struct sha1 *ctx, uint8_t *digest)
{
    const uint64_t bits = ctx->length * 8U;
    uint8_t byte = PAD_START;

    do {
        sha1_update(ctx, &byte, 1);
        byte = 0;
    } while ((ctx->length % SHA1_BLOCK) != LENGTH_OFS);

    for (size_t i = 0; i < sizeof(bits); i++) {
        byte = (uint8_t)(bits >> (56U - (8U * i)));
        sha1_update(ctx, &byte, 1);
    }

    for (size_t i = 0; i < SHA1_SIZE; i++)
        digest[i] = (uint8_t)(ctx->state[i / 4U] >> (24U - (8U * (i % 4U))));
}

/*
 * Begin a digest with the key, padded to a block and changed by a constant.
 */
static void beginKeyed(struct sha1 *ctx, const uint8_t *key,
                       const size_t length, const uint8_t change)
{
    sha1_init(ctx);
    for (size_t i = 0; i < SHA1_BLOCK; i++) {
        const uint8_t byte = ((i < length) ? key[i] : 0) ^ change;
        sha1_update(ctx, &byte, 1);
    }
}

void sha1_hmac(const uint8_t *key, const size_t keyLength, const uint8_t *data,
               const size_t length, uint8_t *mac)
{
    struct sha1 ctx;
    uint8_t shortKey[SHA1_SIZE];
    size_t used = keyLength;

    // A key longer than a block is replaced by its digest
    if (keyLength > SHA1_BLOCK) {
        sha1_init(&ctx);
        sha1_update(&ctx, key, keyLength);
        sha1_final(&ctx, shortKey);
        key = shortKey;
        used = SHA1_SIZE;
    }

    beginKeyed(&ctx, key, used, HMAC_INNER);
    sha1_update(&ctx, data, length);
    sha1_final(&ctx, mac);

    beginKeyed(&ctx, key, used, HMAC_OUTER);
    sha1_update(&ctx, mac, SHA1_SIZE);
    sha1_final(&ctx, mac);
}

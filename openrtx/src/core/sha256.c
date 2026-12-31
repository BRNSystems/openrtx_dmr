/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sha256.h"

#include <string.h>

#define ROUNDS 64
#define SCHEDULE_WORDS 16
#define LENGTH_OFFSET 56 ///< Of the length in the last block.
#define INNER_PAD 0x36
#define OUTER_PAD 0x5C

// FIPS 180-4, 5.3.3
static const uint32_t initial[SHA256_BYTES / 4] = {
    0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
    0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19,
};

// FIPS 180-4, 4.2.2
static const uint32_t constants[ROUNDS] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1,
    0x923F82A4, 0xAB1C5ED5, 0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3,
    0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174, 0xE49B69C1, 0xEFBE4786,
    0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147,
    0x06CA6351, 0x14292967, 0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13,
    0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85, 0xA2BFE8A1, 0xA81A664B,
    0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A,
    0x5B9CCA4F, 0x682E6FF3, 0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208,
    0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

static uint32_t rotate(const uint32_t x, const uint8_t n)
{
    return (x >> n) | (x << (32 - n));
}

static uint32_t readWord(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8) | p[3];
}

static void writeWord(uint8_t *p, const uint32_t word)
{
    p[0] = word >> 24;
    p[1] = word >> 16;
    p[2] = word >> 8;
    p[3] = word;
}

/*
 * Word t of the message schedule (6.2.2), of which only the last 16 are
 * kept.
 */
static uint32_t schedule(uint32_t *w, const uint8_t t)
{
    if (t < SCHEDULE_WORDS)
        return w[t];

    const uint32_t a = w[(t - 15) % SCHEDULE_WORDS];
    const uint32_t b = w[(t - 2) % SCHEDULE_WORDS];
    const uint32_t s0 = rotate(a, 7) ^ rotate(a, 18) ^ (a >> 3);
    const uint32_t s1 = rotate(b, 17) ^ rotate(b, 19) ^ (b >> 10);

    w[t % SCHEDULE_WORDS] += s0 + w[(t - 7) % SCHEDULE_WORDS] + s1;
    return w[t % SCHEDULE_WORDS];
}

static void processBlock(struct sha256 *ctx)
{
    uint32_t w[SCHEDULE_WORDS];
    uint32_t v[SHA256_BYTES / 4];

    for (size_t i = 0; i < SCHEDULE_WORDS; i++)
        w[i] = readWord(ctx->block + (4 * i));
    memcpy(v, ctx->state, sizeof(v));

    for (uint8_t t = 0; t < ROUNDS; t++) {
        const uint32_t e = v[4];
        const uint32_t a = v[0];
        const uint32_t sum1 = rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25);
        const uint32_t sum0 = rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22);
        const uint32_t choice = (e & v[5]) ^ (~e & v[6]);
        const uint32_t majority = (a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]);
        const uint32_t t1 = v[7] + sum1 + choice + constants[t]
                          + schedule(w, t);

        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + sum0 + majority;
    }

    for (size_t i = 0; i < (SHA256_BYTES / 4); i++)
        ctx->state[i] += v[i];
}

void sha256_init(struct sha256 *ctx)
{
    memcpy(ctx->state, initial, sizeof(ctx->state));
    ctx->len = 0;
}

void sha256_update(struct sha256 *ctx, const void *data, const size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t left = len;

    while (left > 0) {
        const size_t used = ctx->len % SHA256_BLOCK_BYTES;
        const size_t space = SHA256_BLOCK_BYTES - used;
        const size_t n = (left < space) ? left : space;

        memcpy(ctx->block + used, p, n);
        ctx->len += n;
        p += n;
        left -= n;
        if (n == space)
            processBlock(ctx);
    }
}

void sha256_final(struct sha256 *ctx, uint8_t *digest)
{
    const uint32_t len = ctx->len;
    size_t used = len % SHA256_BLOCK_BYTES;

    ctx->block[used++] = 0x80;
    if (used > LENGTH_OFFSET) {
        memset(ctx->block + used, 0x00, SHA256_BLOCK_BYTES - used);
        processBlock(ctx);
        used = 0;
    }
    memset(ctx->block + used, 0x00, SHA256_BLOCK_BYTES - used);
    writeWord(ctx->block + LENGTH_OFFSET, len >> 29);
    writeWord(ctx->block + LENGTH_OFFSET + 4, len << 3);
    processBlock(ctx);

    for (size_t i = 0; i < (SHA256_BYTES / 4); i++)
        writeWord(digest + (4 * i), ctx->state[i]);
}

void hmacSha256_init(struct hmacSha256 *ctx, const void *key, const size_t len)
{
    uint8_t *pad = ctx->outer;

    memset(pad, 0x00, SHA256_BLOCK_BYTES);
    if (len > SHA256_BLOCK_BYTES) {
        sha256_init(&ctx->hash);
        sha256_update(&ctx->hash, key, len);
        sha256_final(&ctx->hash, pad);
    } else {
        memcpy(pad, key, len);
    }

    for (size_t i = 0; i < SHA256_BLOCK_BYTES; i++)
        pad[i] ^= INNER_PAD;
    sha256_init(&ctx->hash);
    sha256_update(&ctx->hash, pad, SHA256_BLOCK_BYTES);

    for (size_t i = 0; i < SHA256_BLOCK_BYTES; i++)
        pad[i] ^= INNER_PAD ^ OUTER_PAD;
}

void hmacSha256_update(struct hmacSha256 *ctx, const void *data,
                       const size_t len)
{
    sha256_update(&ctx->hash, data, len);
}

void hmacSha256_final(struct hmacSha256 *ctx, uint8_t *mac)
{
    sha256_final(&ctx->hash, mac);
    sha256_init(&ctx->hash);
    sha256_update(&ctx->hash, ctx->outer, SHA256_BLOCK_BYTES);
    sha256_update(&ctx->hash, mac, SHA256_BYTES);
    sha256_final(&ctx->hash, mac);
}

bool sha256_same(const void *a, const void *b, const size_t len)
{
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    uint8_t different = 0;

    for (size_t i = 0; i < len; i++)
        different |= x[i] ^ y[i];

    return different == 0;
}

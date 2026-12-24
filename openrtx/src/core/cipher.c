/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <string.h>
#include "core/cipher.h"
#include "core/utils.h"

#define LETTERS 26
#define MORSE_MAX 7 ///< Longest Morse group, with its NUL.

static const char *const names[CIPHER_COUNT] = {
    [CIPHER_CAESAR] = "Caesar", [CIPHER_ROT13] = "ROT13",
    [CIPHER_ATBASH] = "Atbash", [CIPHER_VIGENERE] = "Vigenere",
    [CIPHER_MORSE] = "Morse",   [CIPHER_HEX] = "Hex",
    [CIPHER_BASE64] = "Base64", [CIPHER_BINARY] = "Binary",
};

/*
 * ITU-R M.1677-1 Morse code: letters, digits and the common punctuation.
 */
static const struct {
    char c;
    const char *code;
} morse[] = {
    { 'A', ".-" },     { 'B', "-..." },   { 'C', "-.-." },   { 'D', "-.." },
    { 'E', "." },      { 'F', "..-." },   { 'G', "--." },    { 'H', "...." },
    { 'I', ".." },     { 'J', ".---" },   { 'K', "-.-" },    { 'L', ".-.." },
    { 'M', "--" },     { 'N', "-." },     { 'O', "---" },    { 'P', ".--." },
    { 'Q', "--.-" },   { 'R', ".-." },    { 'S', "..." },    { 'T', "-" },
    { 'U', "..-" },    { 'V', "...-" },   { 'W', ".--" },    { 'X', "-..-" },
    { 'Y', "-.--" },   { 'Z', "--.." },   { '0', "-----" },  { '1', ".----" },
    { '2', "..---" },  { '3', "...--" },  { '4', "....-" },  { '5', "....." },
    { '6', "-...." },  { '7', "--..." },  { '8', "---.." },  { '9', "----." },
    { '.', ".-.-.-" }, { ',', "--..--" }, { '?', "..--.." }, { '/', "-..-." },
    { '=', "-...-" },  { '+', ".-.-." },  { '-', "-....-" }, { '@', ".--.-." },
    { '(', "-.--." },  { ')', "-.--.-" }, { ':', "---..." }, { '\'', ".----." },
};

static const char base64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/**
 * Output with a size limit: a byte that does not fit sets full.
 */
struct sink {
    char *out;
    size_t size;
    size_t len;
    bool full;
};

static void put(struct sink *s, const char c)
{
    if ((s->len + 1) >= s->size) {
        s->full = true;
        return;
    }

    s->out[s->len++] = c;
    s->out[s->len] = '\0';
}

static void putString(struct sink *s, const char *text)
{
    while (*text != '\0')
        put(s, *text++);
}

const char *cipher_name(const uint8_t kind)
{
    return (kind < CIPHER_COUNT) ? names[kind] : "";
}

bool cipher_hasKey(const uint8_t kind)
{
    return (kind == CIPHER_CAESAR) || (kind == CIPHER_VIGENERE);
}

/*
 * A letter shifted by shift places, its case kept; anything else as it is.
 */
static char shiftLetter(const char c, const int shift)
{
    if (!isalpha((unsigned char)c))
        return c;

    const char base = isupper((unsigned char)c) ? 'A' : 'a';
    const int pos = (c - base + shift % LETTERS + LETTERS) % LETTERS;
    return (char)(base + pos);
}

static int caesar(struct sink *s, const char *in, const char *key,
                  const bool decode)
{
    int shift = 0;

    for (const char *k = key; *k != '\0'; k++) {
        if (!isdigit((unsigned char)*k) || (shift > LETTERS))
            return -EINVAL;
        shift = (shift * 10) + (*k - '0');
    }
    if ((shift < 1) || (shift >= LETTERS))
        return -EINVAL;

    for (; *in != '\0'; in++)
        put(s, shiftLetter(*in, decode ? -shift : shift));

    return 0;
}

static int vigenere(struct sink *s, const char *in, const char *key,
                    const bool decode)
{
    const size_t keyLen = strlen(key);

    for (size_t i = 0; i < keyLen; i++) {
        if (!isalpha((unsigned char)key[i]))
            return -EINVAL;
    }
    if (keyLen == 0)
        return -EINVAL;

    // The key advances on letters only, as it is usually taught
    size_t k = 0;
    for (; *in != '\0'; in++) {
        int shift = 0;
        if (isalpha((unsigned char)*in)) {
            shift = toupper((unsigned char)key[k % keyLen]) - 'A';
            k++;
        }
        put(s, shiftLetter(*in, decode ? -shift : shift));
    }

    return 0;
}

static void atbash(struct sink *s, const char *in)
{
    for (; *in != '\0'; in++) {
        char c = *in;
        if (isalpha((unsigned char)c)) {
            const char base = isupper((unsigned char)c) ? 'A' : 'a';
            c = (char)(base + (LETTERS - 1 - (c - base)));
        }
        put(s, c);
    }
}

static void morseEncode(struct sink *s, const char *in)
{
    bool first = true;

    for (; *in != '\0'; in++) {
        if (*in == ' ') {
            putString(s, " /");
            continue;
        }
        const char c = (char)toupper((unsigned char)*in);
        for (size_t i = 0; i < ARRAY_SIZE(morse); i++) {
            if (morse[i].c == c) {
                if (!first)
                    put(s, ' ');
                putString(s, morse[i].code);
                first = false;
                break;
            }
        }
    }
}

static int morseDecode(struct sink *s, const char *in)
{
    while (*in != '\0') {
        while (*in == ' ')
            in++;
        if (*in == '/') {
            put(s, ' ');
            in++;
            continue;
        }
        if (*in == '\0')
            break;

        char group[MORSE_MAX];
        size_t len = 0;
        while ((*in == '.') || (*in == '-')) {
            if (len == (MORSE_MAX - 1))
                return -EINVAL;
            group[len++] = *in++;
        }
        group[len] = '\0';
        if ((len == 0) || ((*in != ' ') && (*in != '/') && (*in != '\0')))
            return -EINVAL;

        size_t i = 0;
        while ((i < ARRAY_SIZE(morse)) && (strcmp(morse[i].code, group) != 0))
            i++;
        if (i == ARRAY_SIZE(morse))
            return -EINVAL;
        put(s, morse[i].c);
    }

    return 0;
}

static int hexValue(const char c)
{
    if (isdigit((unsigned char)c))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    if ((c >= 'A') && (c <= 'F'))
        return c - 'A' + 10;
    return -1;
}

static void hexEncode(struct sink *s, const char *in)
{
    static const char digits[] = "0123456789ABCDEF";

    for (; *in != '\0'; in++) {
        put(s, digits[(uint8_t)*in >> 4]);
        put(s, digits[(uint8_t)*in & 0x0F]);
    }
}

static int hexDecode(struct sink *s, const char *in)
{
    while (*in != '\0') {
        if (*in == ' ') {
            in++;
            continue;
        }
        const int hi = hexValue(in[0]);
        const int lo = (hi < 0) ? -1 : hexValue(in[1]);
        if (lo < 0)
            return -EINVAL;
        put(s, (char)((hi << 4) | lo));
        in += 2;
    }

    return 0;
}

static void base64Encode(struct sink *s, const char *in)
{
    const size_t len = strlen(in);

    for (size_t i = 0; i < len; i += 3) {
        const uint8_t *b = (const uint8_t *)in + i;
        const size_t n = ((len - i) < 3) ? (len - i) : 3;
        const uint32_t v = ((uint32_t)b[0] << 16)
                         | ((n > 1) ? ((uint32_t)b[1] << 8) : 0)
                         | ((n > 2) ? b[2] : 0);

        put(s, base64[(v >> 18) & 0x3F]);
        put(s, base64[(v >> 12) & 0x3F]);
        put(s, (n > 1) ? base64[(v >> 6) & 0x3F] : '=');
        put(s, (n > 2) ? base64[v & 0x3F] : '=');
    }
}

static int base64Decode(struct sink *s, const char *in)
{
    uint32_t v = 0;
    int bits = 0;

    for (; (*in != '\0') && (*in != '='); in++) {
        if (*in == ' ')
            continue;
        const char *p = strchr(base64, *in);
        if (p == NULL)
            return -EINVAL;
        v = (v << 6) | (uint32_t)(p - base64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            put(s, (char)((v >> bits) & 0xFF));
        }
    }

    return 0;
}

static void binaryEncode(struct sink *s, const char *in)
{
    for (const char *c = in; *c != '\0'; c++) {
        if (c != in)
            put(s, ' ');
        for (int bit = 7; bit >= 0; bit--)
            put(s, (((uint8_t)*c >> bit) & 1) ? '1' : '0');
    }
}

static int binaryDecode(struct sink *s, const char *in)
{
    uint8_t byte = 0;
    int bits = 0;

    for (; *in != '\0'; in++) {
        if (*in == ' ')
            continue;
        if ((*in != '0') && (*in != '1'))
            return -EINVAL;
        byte = (uint8_t)((byte << 1) | (*in - '0'));
        if (++bits == 8) {
            put(s, (char)byte);
            bits = 0;
            byte = 0;
        }
    }

    return (bits == 0) ? 0 : -EINVAL;
}

int cipher_apply(const uint8_t kind, const bool decode, const char *in,
                 const char *key, char *out, const size_t outSize)
{
    struct sink s = { .out = out, .size = outSize };
    int ret = 0;

    out[0] = '\0';
    switch (kind) {
        case CIPHER_CAESAR:
            ret = caesar(&s, in, key, decode);
            break;
        case CIPHER_ROT13:
            ret = caesar(&s, in, "13", false);
            break;
        case CIPHER_ATBASH:
            atbash(&s, in);
            break;
        case CIPHER_VIGENERE:
            ret = vigenere(&s, in, key, decode);
            break;
        case CIPHER_MORSE:
            if (decode)
                ret = morseDecode(&s, in);
            else
                morseEncode(&s, in);
            break;
        case CIPHER_HEX:
            if (decode)
                ret = hexDecode(&s, in);
            else
                hexEncode(&s, in);
            break;
        case CIPHER_BASE64:
            if (decode)
                ret = base64Decode(&s, in);
            else
                base64Encode(&s, in);
            break;
        case CIPHER_BINARY:
            if (decode)
                ret = binaryDecode(&s, in);
            else
                binaryEncode(&s, in);
            break;
        default:
            ret = -EINVAL;
            break;
    }

    if ((ret == 0) && s.full)
        ret = -ENOSPC;

    return ret;
}

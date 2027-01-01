/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http.h"
#include "core/sha256.h"
#include "core/utils.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NONCE_FIELD 8       ///< Digits of the serial number, and the time.
#define NONCE_MAC_BYTES 8
#define NONCE_MS 600000     ///< How long a nonce is taken.
#define COUNT_DIGITS 8      ///< Of nc.
#define COUNT_WINDOW 32     ///< Bits of httpNonce.seen.
#define HEX_BASE 16
#define PIECE 32            ///< Bytes a long text is cut into.

static const char hexDigits[] = "0123456789abcdef";

/*
 * Writing
 */

static void putBytes(struct httpText *t, const char *text, const size_t len)
{
    if (t->full)
        return;
    if (len <= t->skip) {
        t->skip -= len;
        return;
    }
    t->skip = 0;
    if (len > (t->size - t->len)) {
        t->full = true;
        return;
    }

    memcpy(t->buf + t->len, text, len);
    t->len += len;
}

void http_put(struct httpText *t, const char *text)
{
    const char *const end = text + strlen(text);

    while ((text < end) && !t->full) {
        const size_t left = end - text;
        const size_t len = (left < PIECE) ? left : PIECE;
        putBytes(t, text, len);
        text += len;
    }
}

void http_printf(struct httpText *t, const char *format, ...)
{
    const size_t room = t->size - t->len;
    va_list args;

    va_start(args, format);
    const int len = vsniprintf(t->buf + t->len, room, format, args);
    va_end(args);

    if (t->full)
        return;
    if ((len >= 0) && ((size_t)len <= t->skip)) {
        t->skip -= len;
        return;
    }
    t->skip = 0;

    // The NUL needs its place too
    if ((len < 0) || ((size_t)len >= room))
        t->full = true;
    else
        t->len += len;
}

void http_putEscaped(struct httpText *t, const char *text)
{
    for (; *text != '\0'; text++) {
        const char ch = *text;

        if ((ch == '&') || (ch == '<') || (ch == '>') || (ch == '"')
            || (ch == '\''))
            http_printf(t, "&#%d;", ch);
        else if ((uint8_t)ch < ' ')
            putBytes(t, " ", 1);
        else
            putBytes(t, &ch, 1);
    }
}

void http_putJson(struct httpText *t, const char *text)
{
    for (; *text != '\0'; text++) {
        const uint8_t ch = *text;

        if ((ch < ' ') || (ch == '"') || (ch == '\\') || (ch == '<')
            || (ch > '~'))
            http_printf(t, "\\u%04x", ch);
        else
            putBytes(t, text, 1);
    }
}

static bool isPlain(const char ch)
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || ((ch >= '0') && (ch <= '9')) || (strchr("-._~/", ch) != NULL);
}

void http_putUrl(struct httpText *t, const char *text)
{
    for (; *text != '\0'; text++) {
        if (isPlain(*text))
            putBytes(t, text, 1);
        else
            http_printf(t, "%%%02X", (uint8_t)*text);
    }
}

/*
 * Reading
 */

int http_hexDigit(const char ch)
{
    if ((ch >= '0') && (ch <= '9'))
        return ch - '0';
    if ((ch >= 'a') && (ch <= 'f'))
        return ch - 'a' + 10;
    if ((ch >= 'A') && (ch <= 'F'))
        return ch - 'A' + 10;

    return -1;
}

int http_decode(char *out, const size_t size, const char *in, const size_t len,
                const bool form)
{
    size_t n = 0;

    for (size_t i = 0; i < len; i++) {
        char ch = in[i];

        if (ch == '%') {
            if ((len - i) < 3)
                return -EINVAL;
            const int high = http_hexDigit(in[i + 1]);
            const int low = http_hexDigit(in[i + 2]);
            if ((high < 0) || (low < 0))
                return -EINVAL;
            ch = (high << 4) | low;
            i += 2;
        } else if ((ch == '+') && form) {
            ch = ' ';
        }

        // The lines of a text area too: a value is one line
        if (form && ((ch == '\r') || (ch == '\n') || (ch == '\t')))
            ch = ' ';
        if (((uint8_t)ch < ' ') || (ch == 0x7F) || ((n + 1) >= size))
            return -EINVAL;
        out[n++] = ch;
    }

    out[n] = '\0';
    return n;
}

int http_formValue(const char *form, const size_t len, const char *name,
                   char *out, const size_t size)
{
    const size_t nameLen = strlen(name);
    const char *p = form;
    const char *const end = form + len;

    out[0] = '\0';
    while (p < end) {
        const char *next = (const char *)memchr(p, '&', end - p);
        if (next == NULL)
            next = end;

        const size_t size1 = next - p;
        if ((size1 > nameLen) && (p[nameLen] == '=')
            && (memcmp(p, name, nameLen) == 0)) {
            const char *value = p + nameLen + 1;
            const int ret = http_decode(out, size, value, next - value, true);
            if (ret < 0)
                out[0] = '\0';
            return ret;
        }
        p = next + 1;
    }

    return -ENOENT;
}

/*
 * A character in UTF-8, RFC 3629.
 *
 * @return its bytes, 0 for none.
 */
static size_t readCharacter(const uint8_t *p, uint32_t *code)
{
    static const uint32_t least[] = { 0, 0, 0x80, 0x800, 0x10000 };
    size_t len = 1;

    if (p[0] < 0x80) {
        *code = p[0];
        return 1;
    }
    if ((p[0] & 0xE0) == 0xC0)
        len = 2;
    else if ((p[0] & 0xF0) == 0xE0)
        len = 3;
    else if ((p[0] & 0xF8) == 0xF0)
        len = 4;
    else
        return 0;

    *code = p[0] & (0x7F >> len);
    for (size_t i = 1; i < len; i++) {
        // A NUL is none of these
        if ((p[i] & 0xC0) != 0x80)
            return 0;
        *code = (*code << 6) | (p[i] & 0x3F);
    }

    const bool surrogate = (*code >= 0xD800) && (*code <= 0xDFFF);
    return ((*code < least[len]) || surrogate || (*code > 0x10FFFF)) ? 0 : len;
}

/*
 * Whether a character may stand in the text of a stranger.
 */
static bool isSeen(const uint32_t code)
{
    static const uint32_t hidden[][2] = {
        { 0x0000, 0x001F }, { 0x007F, 0x009F }, { 0x200B, 0x200F },
        { 0x2028, 0x202E }, { 0x2060, 0x206F }, { 0xFEFF, 0xFEFF },
    };

    for (size_t i = 0; i < ARRAY_SIZE(hidden); i++) {
        if ((code >= hidden[i][0]) && (code <= hidden[i][1]))
            return false;
    }

    return true;
}

size_t http_clean(char *text, const size_t max)
{
    const uint8_t *from = (const uint8_t *)text;
    size_t kept = 0;

    while (*from != '\0') {
        uint32_t code;
        const size_t len = readCharacter(from, &code);

        if ((len > 0) && isSeen(code) && ((code != ' ') || (kept > 0))) {
            if ((kept + len) > max)
                break;
            memmove(text + kept, from, len);
            kept += len;
        }
        from += (len > 0) ? len : 1;
    }

    while ((kept > 0) && (text[kept - 1] == ' '))
        kept--;
    text[kept] = '\0';
    return kept;
}

char *http_header(char *line, const char *name)
{
    const size_t len = strlen(name);

    if ((strncasecmp(line, name, len) != 0) || (line[len] != ':'))
        return NULL;

    char *value = line + len + 1;
    value += strspn(value, " \t");
    size_t valueLen = strlen(value);
    while ((valueLen > 0) && (strchr(" \t\r", value[valueLen - 1]) != NULL))
        valueLen--;
    value[valueLen] = '\0';
    return value;
}

/*
 * Digest authentication
 */

/**
 * The parameters of the credentials, RFC 7616, 3.4.
 */
struct credentials {
    const char *username;
    const char *realm;
    const char *nonce;
    const char *uri;
    const char *response;
    const char *algorithm;
    const char *cnonce;
    const char *qop;
    const char *nc;
};

static const char *const parameterNames[] = {
    "username", "realm",  "nonce", "uri", "response",
    "algorithm", "cnonce", "qop",   "nc",
};

void http_hex(char *out, const uint8_t *data, const size_t len)
{
    for (size_t i = 0; i < len; i++) {
        *out++ = hexDigits[data[i] >> 4];
        *out++ = hexDigits[data[i] & 0x0F];
    }
    *out = '\0';
}

void httpAuth_init(struct httpAuth *a, uint32_t (*random)(void))
{
    memset(a, 0x00, sizeof(*a));
    for (size_t i = 0; i < ARRAY_SIZE(a->secret); i++)
        a->secret[i] = random();
}

static void makeNonce(const struct httpAuth *a, const uint32_t serial,
                      const uint32_t time, char *out)
{
    struct hmacSha256 ctx;
    uint8_t mac[SHA256_BYTES];

    sniprintf(out, HTTP_NONCE_SIZE, "%08lx%08lx", (unsigned long)serial,
              (unsigned long)time);
    hmacSha256_init(&ctx, a->secret, sizeof(a->secret));
    hmacSha256_update(&ctx, out, 2 * NONCE_FIELD);
    hmacSha256_final(&ctx, mac);
    http_hex(out + (2 * NONCE_FIELD), mac, NONCE_MAC_BYTES);
}

void httpAuth_nonce(struct httpAuth *a, const uint32_t now, char *out)
{
    a->serial++;
    makeNonce(a, a->serial, now, out);
}

char *http_parameter(char **text, char **value)
{
    char *name = *text + strspn(*text, " \t,");
    char *p = name + strcspn(name, "=");

    if (*p != '=')
        return NULL;
    *p++ = '\0';

    if (*p == '"') {
        *value = ++p;
        p += strcspn(p, "\"\\");
        // Escaped characters: none of ours need them
        if (*p != '"')
            return NULL;
    } else {
        *value = p;
        p += strcspn(p, " \t,");
    }
    if (*p != '\0')
        *p++ = '\0';

    *text = p;
    return name;
}

static bool readCredentials(char *value, struct credentials *c)
{
    static const char scheme[] = "Digest ";
    const char **fields = (const char **)c;
    char *text = value + sizeof(scheme) - 1;
    char *name;
    char *found;

    memset(c, 0x00, sizeof(*c));
    if (strncasecmp(value, scheme, sizeof(scheme) - 1) != 0)
        return false;

    while ((name = http_parameter(&text, &found)) != NULL) {
        for (size_t i = 0; i < ARRAY_SIZE(parameterNames); i++) {
            if (strcasecmp(name, parameterNames[i]) == 0)
                fields[i] = found;
        }
    }

    for (size_t i = 0; i < ARRAY_SIZE(parameterNames); i++) {
        if (fields[i] == NULL)
            return false;
    }

    return (strcmp(c->realm, HTTP_REALM) == 0)
        && (strcasecmp(c->algorithm, "SHA-256") == 0)
        && (strcmp(c->qop, "auth") == 0) && (strlen(c->nc) == COUNT_DIGITS)
        && (strlen(c->nonce) == (HTTP_NONCE_SIZE - 1));
}

void http_hash(char *out, const char *const *texts, const size_t count)
{
    struct sha256 ctx;
    uint8_t digest[SHA256_BYTES];

    sha256_init(&ctx);
    for (size_t i = 0; i < count; i++) {
        if (i > 0)
            sha256_update(&ctx, ":", 1);
        sha256_update(&ctx, texts[i], strlen(texts[i]));
    }
    sha256_final(&ctx, digest);
    http_hex(out, digest, sizeof(digest));
}

/*
 * Whether the response is that of the password, RFC 7616, 3.4.1.
 */
static bool responseRight(const struct credentials *c, const char *password,
                          const char *method)
{
    char user[HTTP_HASH_SIZE];
    char request[HTTP_HASH_SIZE];
    char right[HTTP_HASH_SIZE];
    const char *const a1[] = { c->username, HTTP_REALM, password };
    const char *const a2[] = { method, c->uri };
    const char *const all[] = { user, c->nonce, c->nc, c->cnonce, c->qop,
                                request };

    http_hash(user, a1, ARRAY_SIZE(a1));
    http_hash(request, a2, ARRAY_SIZE(a2));
    http_hash(right, all, ARRAY_SIZE(all));

    return (strlen(c->response) == (HTTP_HASH_SIZE - 1))
        && sha256_same(c->response, right, HTTP_HASH_SIZE - 1);
}

/*
 * A number of eight hexadecimal digits.
 */
static uint32_t readField(const char *text)
{
    char digits[NONCE_FIELD + 1];

    memcpy(digits, text, NONCE_FIELD);
    digits[NONCE_FIELD] = '\0';
    return strtoul(digits, NULL, HEX_BASE);
}

static struct httpNonce *findNonce(struct httpAuth *a, const uint32_t serial)
{
    for (size_t i = 0; i < HTTP_NONCES; i++) {
        if ((a->used[i].count != 0) && (a->used[i].serial == serial))
            return &a->used[i];
    }

    return NULL;
}

/*
 * A place for a nonce used for the first time: free, or that of the oldest,
 * which then is not taken any more.
 */
static struct httpNonce *addNonce(struct httpAuth *a, const uint32_t serial)
{
    struct httpNonce *oldest = &a->used[0];

    for (size_t i = 1; i < HTTP_NONCES; i++) {
        if (a->used[i].serial < oldest->serial)
            oldest = &a->used[i];
    }

    if (oldest->serial > a->floor)
        a->floor = oldest->serial;
    memset(oldest, 0x00, sizeof(*oldest));
    oldest->serial = serial;
    return oldest;
}

/*
 * Take a count of a nonce once: also when some came in another order.
 */
static bool takeCount(struct httpNonce *nonce, const uint32_t count)
{
    if (count > nonce->count) {
        const uint32_t step = count - nonce->count;
        nonce->seen = (step < COUNT_WINDOW) ? (nonce->seen << step) : 0;
        nonce->seen |= 1;
        nonce->count = count;
        return true;
    }

    const uint32_t age = nonce->count - count;
    if ((age >= COUNT_WINDOW) || ((nonce->seen & (1UL << age)) != 0))
        return false;

    nonce->seen |= 1UL << age;
    return true;
}

/*
 * Whether a nonce was made here, and not too long ago.
 */
static bool nonceOurs(const struct httpAuth *a, const char *nonce,
                      const uint32_t now)
{
    char right[HTTP_NONCE_SIZE];
    const uint32_t time = readField(nonce + NONCE_FIELD);

    makeNonce(a, readField(nonce), time, right);
    return sha256_same(right, nonce, HTTP_NONCE_SIZE - 1)
        && ((now - time) < NONCE_MS);
}

static bool nonceRight(struct httpAuth *a, const struct credentials *c,
                       const uint32_t now)
{
    const uint32_t serial = readField(c->nonce);
    const uint32_t count = readField(c->nc);

    if (!nonceOurs(a, c->nonce, now) || (count == 0))
        return false;

    struct httpNonce *nonce = findNonce(a, serial);
    if (nonce == NULL) {
        if (serial <= a->floor)
            return false;
        nonce = addNonce(a, serial);
    }

    return takeCount(nonce, count);
}

uint8_t httpAuth_check(struct httpAuth *a, const struct netPasswords *passwords,
                       const char *method, const char *target, char *value,
                       const uint32_t now)
{
    struct credentials c;

    if ((readCredentials(value, &c) == false) || (strcmp(c.uri, target) != 0))
        return HTTP_AUTH_NONE;

    // Who proved the password with this nonce before need not wait
    if ((netAuth_wait(&a->limit, now) != 0)
        && ((findNonce(a, readField(c.nonce)) == NULL)
            || !nonceOurs(a, c.nonce, now)))
        return HTTP_AUTH_WAIT;

    const bool full = responseRight(&c, passwords->full, method);
    if (!full
        && ((passwords->read[0] == '\0')
            || !responseRight(&c, passwords->read, method))) {
        netAuth_failed(&a->limit, now);
        return HTTP_AUTH_WRONG;
    }

    if (nonceRight(a, &c, now) == false)
        return HTTP_AUTH_STALE;

    a->limit.failures = 0;
    return full ? HTTP_AUTH_OK : HTTP_AUTH_READ;
}

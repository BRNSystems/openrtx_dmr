/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_client.h"
#include "core/utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define STATUS_NO_CONTENT 204
#define STATUS_NOT_MODIFIED 304
#define STATUS_FINAL 200
#define STATUS_LINE_MIN 12    ///< "HTTP/1.1 200"
#define STATUS_AT 9
#define CHUNK_MAX 0xFFFFFFFUL ///< Longest chunk or body believed.
#define DECIMAL 10
#define HEX 16
#define COUNT_SIZE 9 ///< Eight digits of nc.
#define CNONCE_WORDS 4

enum httpPart {
    PART_STATUS = 0,
    PART_HEADER,
    PART_BODY,       ///< Bytes of the body or of a chunk.
    PART_CHUNK_SIZE, ///< The line with the length of the next chunk.
    PART_CHUNK_END,  ///< The empty line after a chunk.
    PART_TRAILER,    ///< Lines after the last chunk.
};

void httpReply_init(struct httpReply *r)
{
    memset(r, 0x00, sizeof(*r));
}

static void takeStatus(struct httpReply *r)
{
    char *end;

    if ((r->lineLen < STATUS_LINE_MIN)
        || (strncmp(r->line, "HTTP/1.", 7) != 0)) {
        r->broken = true;
        return;
    }

    const unsigned long status = strtoul(r->line + STATUS_AT, &end, DECIMAL);
    if ((end != (r->line + STATUS_LINE_MIN)) || (status < 100)) {
        r->broken = true;
        return;
    }
    r->status = status;
    r->part = PART_HEADER;
}

/*
 * A number that ends its text, or the text up to an extension.
 */
static bool readSize(const char *text, const int base, uint32_t *size)
{
    char *end;

    // No sign and no 0x
    if (strspn(text, "0123456789abcdefABCDEF") == 0)
        return false;
    const unsigned long value = strtoul(text, &end, base);
    if ((strchr(" \t;", *end) == NULL) || (value > CHUNK_MAX))
        return false;

    *size = value;
    return true;
}

static uint8_t contentOf(const char *type)
{
    if ((strncasecmp(type, "text/html", 9) == 0)
        || (strncasecmp(type, "application/xhtml+xml", 21) == 0))
        return HTTP_CONTENT_HTML;

    return ((strncasecmp(type, "text/", 5) == 0)
            || (strncasecmp(type, "application/json", 16) == 0)) ?
               HTTP_CONTENT_TEXT :
               HTTP_CONTENT_OTHER;
}

static bool copyText(char *out, const char *text)
{
    const size_t len = strlen(text);

    if (len >= HTTP_CHALLENGE_SIZE)
        return false;
    memcpy(out, text, len + 1);
    return true;
}

/*
 * One WWW-Authenticate line. A server may send several: the one with SHA-256
 * is taken, whatever comes with it.
 */
static void takeChallenge(struct httpReply *r, char *text)
{
    static const char scheme[] = "Digest ";
    struct httpChallenge c = { .scheme = HTTP_SCHEME_OTHER };
    bool sha256 = false;
    bool auth = false;
    char *name;
    char *value;

    if (r->challenge.scheme == HTTP_SCHEME_DIGEST)
        return;
    r->challenge.scheme = HTTP_SCHEME_OTHER;
    if (r->cut || (strncasecmp(text, scheme, sizeof(scheme) - 1) != 0))
        return;

    bool fits = true;
    text += sizeof(scheme) - 1;
    while (fits && ((name = http_parameter(&text, &value)) != NULL)) {
        if (strcasecmp(name, "realm") == 0)
            fits = copyText(c.realm, value);
        else if (strcasecmp(name, "nonce") == 0)
            fits = copyText(c.nonce, value);
        else if (strcasecmp(name, "opaque") == 0)
            fits = copyText(c.opaque, value);
        else if (strcasecmp(name, "algorithm") == 0)
            sha256 = (strcasecmp(value, "SHA-256") == 0);
        else if (strcasecmp(name, "qop") == 0)
            auth = (strncasecmp(value, "auth", 4) == 0)
                && ((value[4] == '\0') || (value[4] == ','));
        else if (strcasecmp(name, "stale") == 0)
            c.stale = (strcasecmp(value, "true") == 0);
    }
    if (!fits || !sha256 || !auth || (c.nonce[0] == '\0'))
        return;

    c.scheme = HTTP_SCHEME_DIGEST;
    r->challenge = c;
}

/*
 * The empty line after the headers.
 */
static void endHead(struct httpReply *r)
{
    // "100 Continue" and the like: the reply is still to come
    if (r->status < STATUS_FINAL) {
        httpReply_init(r);
        return;
    }

    r->bodyBegun = true;
    r->part = r->chunked ? PART_CHUNK_SIZE : PART_BODY;
    r->done = (r->status == STATUS_NO_CONTENT)
           || (r->status == STATUS_NOT_MODIFIED)
           || (!r->chunked && r->sized && (r->left == 0));
}

static void takeHeader(struct httpReply *r)
{
    char *value;

    if (r->lineLen == 0) {
        endHead(r);
    } else if ((value = http_header(r->line, "Content-Length")) != NULL) {
        r->sized = readSize(value, DECIMAL, &r->left);
        r->broken |= (r->sized == false);
    } else if ((value = http_header(r->line, "Transfer-Encoding")) != NULL) {
        // Nothing else was asked for
        r->chunked = (strcasecmp(value, "chunked") == 0);
        r->broken |= (r->chunked == false);
    } else if ((value = http_header(r->line, "Content-Type")) != NULL) {
        r->content = contentOf(value);
    } else if ((value = http_header(r->line, "Location")) != NULL) {
        const size_t len = strlen(value);
        if (!r->cut && (len < sizeof(r->location)))
            memcpy(r->location, value, len + 1);
    } else if ((value = http_header(r->line, "WWW-Authenticate")) != NULL) {
        takeChallenge(r, value);
    }
}

static void takeLine(struct httpReply *r)
{
    switch (r->part) {
        case PART_STATUS:
            takeStatus(r);
            break;
        case PART_HEADER:
            takeHeader(r);
            break;
        case PART_CHUNK_SIZE:
            if (readSize(r->line, HEX, &r->left) == false)
                r->broken = true;
            r->part = (r->left > 0) ? PART_BODY : PART_TRAILER;
            break;
        case PART_CHUNK_END:
            r->broken |= (r->lineLen != 0);
            r->part = PART_CHUNK_SIZE;
            break;
        case PART_TRAILER:
        default:
            r->done = (r->lineLen == 0);
            break;
    }
}

/*
 * Collect a line. Folded header lines are gone since RFC 7230.
 */
static void takeChar(struct httpReply *r, const char ch)
{
    if (ch != '\n') {
        if (r->lineLen < (HTTP_LINE_SIZE - 1))
            r->line[r->lineLen++] = ch;
        else
            r->cut = true;
        return;
    }

    if ((r->lineLen > 0) && (r->line[r->lineLen - 1] == '\r'))
        r->lineLen--;
    r->line[r->lineLen] = '\0';
    // Some of it comes back in a request, where a CR would end a line
    for (size_t i = 0; i < r->lineLen; i++) {
        if ((uint8_t)r->line[i] < ' ')
            r->line[i] = ' ';
    }
    takeLine(r);
    r->lineLen = 0;
    r->cut = false;
}

size_t httpReply_take(struct httpReply *r, uint8_t *data, const size_t len)
{
    size_t kept = 0;
    size_t i = 0;

    while ((i < len) && !r->done && !r->broken) {
        if (r->part != PART_BODY) {
            takeChar(r, data[i++]);
            continue;
        }

        size_t part = len - i;
        if (r->chunked || r->sized) {
            if (part > r->left)
                part = r->left;
            r->left -= part;
        }
        memmove(data + kept, data + i, part);
        kept += part;
        i += part;
        if (r->chunked && (r->left == 0))
            r->part = PART_CHUNK_END;
        else if (r->sized && (r->left == 0))
            r->done = true;
    }

    return kept;
}

void httpReply_end(struct httpReply *r)
{
    if ((r->part == PART_BODY) && !r->chunked && !r->sized)
        r->done = true;
}

/*
 * A typed text between quotes, RFC 9110, 5.6.4.
 */
static void putQuoted(struct httpText *t, const char *text)
{
    for (; *text != '\0'; text++) {
        const bool special = (*text == '"') || (*text == '\\');
        http_printf(t, "%s%c", special ? "\\" : "", *text);
    }
}

/*
 * The credentials, RFC 7616, 3.4.
 */
static void putLogin(struct httpText *t, const char *method, const char *uri,
                     const struct httpLogin *login, struct httpChallenge *c,
                     const uint32_t *random)
{
    char user[HTTP_HASH_SIZE];
    char request[HTTP_HASH_SIZE];
    char response[HTTP_HASH_SIZE];
    char cnonce[(CNONCE_WORDS * 8) + 1];
    char count[COUNT_SIZE];

    c->count++;
    sniprintf(count, sizeof(count), "%08lx", (unsigned long)c->count);
    http_hex(cnonce, (const uint8_t *)random, CNONCE_WORDS * sizeof(*random));

    const char *const a1[] = { login->user, c->realm, login->password };
    const char *const a2[] = { method, uri };
    const char *const all[] = { user, c->nonce, count, cnonce, "auth", request };
    http_hash(user, a1, ARRAY_SIZE(a1));
    http_hash(request, a2, ARRAY_SIZE(a2));
    http_hash(response, all, ARRAY_SIZE(all));

    http_put(t, "Authorization: Digest username=\"");
    putQuoted(t, login->user);
    http_printf(t, "\", realm=\"%s\", ", c->realm);
    http_printf(t, "nonce=\"%s\", uri=\"%s\", response=\"%s\", ", c->nonce, uri,
                response);
    http_printf(t, "algorithm=SHA-256, qop=auth, nc=%s, cnonce=\"%s\"", count,
                cnonce);
    if (c->opaque[0] != '\0')
        http_printf(t, ", opaque=\"%s\"", c->opaque);
    http_put(t, "\r\n");
}

size_t httpClient_request(char *out, const size_t size, const char *url,
                          const char *form, const struct httpLogin *login,
                          struct httpChallenge *challenge,
                          const uint32_t *random)
{
    struct httpText t = { .buf = out, .size = size };
    char host[URL_HOST_SIZE];
    uint16_t port;
    const char *path = url_split(url, host, &port);
    const char *method = (form != NULL) ? "POST" : "GET";

    if (path == NULL)
        return 0;

    http_printf(&t, "%s %s HTTP/1.1\r\nHost: ", method, path);
    http_put(&t, host);
    if (port != 80)
        http_printf(&t, ":%u", port);
    http_put(&t, "\r\nUser-Agent: OpenRTX\r\nAccept: text/*\r\n"
                 "Connection: close\r\n");
    if (login != NULL)
        putLogin(&t, method, path, login, challenge, random);
    if (form != NULL)
        http_printf(&t,
                    "Content-Type: application/x-www-form-urlencoded\r\n"
                    "Content-Length: %u\r\n",
                    (unsigned int)strlen(form));
    http_put(&t, "\r\n");
    if (form != NULL)
        http_put(&t, form);

    return t.full ? 0 : t.len;
}

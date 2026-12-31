/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/url.h"

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define HTTP_PREFIX "http://"
#define FILE_PREFIX "file:"
#define HTTP_LEN (sizeof(HTTP_PREFIX) - 1)
#define FILE_LEN (sizeof(FILE_PREFIX) - 1)
#define HTTP_PORT 80
#define PORT_DIGITS 5
#define DECIMAL 10

/**
 * An address in the making.
 */
struct urlText {
    char *buf;
    size_t len;
    bool full;
};

static void put(struct urlText *t, const char ch)
{
    if (t->len >= (URL_SIZE - 1)) {
        t->full = true;
        return;
    }

    t->buf[t->len++] = ch;
    t->buf[t->len] = '\0';
}

static void putText(struct urlText *t, const char *text, const size_t len)
{
    for (size_t i = 0; i < len; i++)
        put(t, text[i]);
}

static bool isAlnum(const char ch)
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || ((ch >= '0') && (ch <= '9'));
}

/*
 * What has no place in an address is percent-encoded, as browsers do, so
 * that nothing in it can end the line of a request.
 */
static void putSafe(struct urlText *t, const char *text, const size_t len)
{
    static const char digits[] = "0123456789ABCDEF";

    for (size_t i = 0; i < len; i++) {
        const uint8_t ch = text[i];
        if ((ch > ' ') && (ch < 0x7F) && (strchr("\"<>\\^`{|}", ch) == NULL)) {
            put(t, ch);
            continue;
        }
        put(t, '%');
        put(t, digits[ch >> 4]);
        put(t, digits[ch & 0x0F]);
    }
}

/*
 * Length of the scheme with its colon, RFC 3986, 3.1; 0 without one.
 */
static size_t schemeLen(const char *text)
{
    size_t len = 0;

    while (isAlnum(text[len])
           || ((len > 0) && (text[len] != '\0')
               && (strchr("+-.", text[len]) != NULL)))
        len++;

    return ((len > 0) && (text[len] == ':')) ? (len + 1) : 0;
}

/*
 * "host:80" typed has no scheme, though it looks like one.
 */
static bool isPort(const char *text)
{
    const size_t digits = strspn(text, "0123456789");

    return (digits > 0) && ((text[digits] == '\0') || (text[digits] == '/'));
}

/*
 * Host and port, up to the path.
 */
static int putHost(struct urlText *t, const char *text, const size_t len)
{
    size_t host = 0;

    while ((host < len)
           && (isAlnum(text[host]) || (strchr("-._", text[host]) != NULL)))
        host++;
    if ((host == 0) || (host >= URL_HOST_SIZE))
        return -EINVAL;
    for (size_t i = 0; i < host; i++) {
        const bool upper = (text[i] >= 'A') && (text[i] <= 'Z');
        put(t, upper ? (text[i] - 'A' + 'a') : text[i]);
    }

    if (host == len)
        return 0;
    const char *port = text + host + 1;
    const size_t digits = len - host - 1;
    if ((text[host] != ':') || (digits > PORT_DIGITS)
        || (strspn(port, "0123456789") < digits))
        return -EINVAL;
    if (digits == 0)
        return 0;
    const unsigned long value = strtoul(port, NULL, DECIMAL);
    if ((value == 0) || (value > UINT16_MAX))
        return -EINVAL;
    if (value != HTTP_PORT)
        putText(t, text + host, digits + 1);

    return 0;
}

/*
 * Forget the last part of the path, but not its first slash.
 */
static void dropPart(struct urlText *t, const size_t root)
{
    while ((t->len > root) && (t->buf[t->len] != '/'))
        t->len--;
    t->buf[t->len] = '\0';
}

/*
 * Add a path without its "." and ".." parts, RFC 3986, 5.2.4. Before it
 * there is no slash at the end.
 */
static void putPath(struct urlText *t, const size_t root, const char *path,
                    const size_t len)
{
    const char *const end = path + len;

    while (path < end) {
        const char *part = path;
        while ((path < end) && (*path != '/'))
            path++;
        const size_t size = path - part;
        const bool last = (path == end);
        path++;

        const bool up = (size == 2) && (memcmp(part, "..", 2) == 0);
        const bool here = (size == 1) && (part[0] == '.');
        if (up)
            dropPart(t, root);
        if (up || here) {
            if (last)
                put(t, '/');
            continue;
        }
        put(t, '/');
        putSafe(t, part, size);
    }
    if ((len > 0) && (end[-1] == '/') && (t->buf[t->len - 1] != '/'))
        put(t, '/');
    if (t->len == root)
        put(t, '/');
}

/*
 * Where the path starts in an address of ours.
 */
static size_t rootOf(const char *url)
{
    if (strncmp(url, FILE_PREFIX, FILE_LEN) == 0)
        return FILE_LEN;

    return HTTP_LEN + strcspn(url + HTTP_LEN, "/");
}

/*
 * A link within the site of the base.
 */
static void putRelative(struct urlText *t, const char *base, const char *ref,
                        const size_t len)
{
    const size_t root = rootOf(base);
    const size_t basePath = strcspn(base + root, "?");
    const size_t path = strcspn(ref, "?#");

    putText(t, base, root);
    if (len == 0) {
        // The page itself
        putText(t, base + root, strlen(base + root));
    } else if (ref[0] == '?') {
        putText(t, base + root, basePath);
    } else if (ref[0] == '/') {
        putPath(t, root, ref + 1, path - 1);
    } else {
        putText(t, base + root, basePath);
        dropPart(t, root);
        putPath(t, root, ref, path);
    }
    putSafe(t, ref + path, len - path);
}

int url_resolve(char *out, const char *base, const char *ref)
{
    struct urlText t = { .buf = out, .len = 0, .full = false };
    const char *rest = ref + strspn(ref, " \t\r\n");
    size_t scheme = schemeLen(rest);

    out[0] = '\0';
    if ((base == NULL) && isPort(rest + scheme))
        scheme = 0;
    if (strncasecmp(rest, FILE_PREFIX, FILE_LEN) == 0) {
        if ((base != NULL) && (url_file(base) == NULL))
            return -EPERM;
        rest += scheme;
        rest += strspn(rest, "/");
        putText(&t, FILE_PREFIX, FILE_LEN);
        putPath(&t, FILE_LEN, rest, strcspn(rest, "?#"));
        return t.full ? -ENAMETOOLONG : 0;
    }
    if ((scheme != 0) && (strncasecmp(rest, HTTP_PREFIX, scheme) != 0))
        return -EPROTONOSUPPORT;

    rest += scheme;
    const size_t len = strcspn(rest, "#");
    const bool hasHost = (strncmp(rest, "//", 2) == 0);
    if (!hasHost && (base != NULL)) {
        putRelative(&t, base, rest, len);
        return t.full ? -ENAMETOOLONG : 0;
    }

    if (hasHost)
        rest += 2;
    const size_t host = strcspn(rest, "/?#");
    putText(&t, HTTP_PREFIX, HTTP_LEN);
    const int ret = putHost(&t, rest, host);
    if (ret != 0)
        return ret;
    rest += host;

    const size_t path = strcspn(rest, "?#");
    const bool slash = (rest[0] == '/');
    putPath(&t, t.len, slash ? (rest + 1) : rest, slash ? (path - 1) : 0);
    rest += path;
    putSafe(&t, rest, strcspn(rest, "#"));
    return t.full ? -ENAMETOOLONG : 0;
}

const char *url_split(const char *url, char *host, uint16_t *port)
{
    if (url_file(url) != NULL)
        return NULL;

    const char *const start = url + HTTP_LEN;
    const size_t len = strcspn(start, ":/");

    memcpy(host, start, len);
    host[len] = '\0';
    *port = (start[len] == ':') ? strtoul(start + len + 1, NULL, DECIMAL) :
                                  HTTP_PORT;
    return url + rootOf(url);
}

const char *url_file(const char *url)
{
    return (strncmp(url, FILE_PREFIX, FILE_LEN) == 0) ? (url + FILE_LEN) : NULL;
}

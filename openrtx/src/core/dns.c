/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dns.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

// RFC 1035, 4.1
#define HEADER_BYTES 12
#define LABEL_MAX 63
#define QUESTION_TAIL 4 ///< Type and class.
#define RECORD_BYTES 10 ///< Type, class, time to live and length.
#define POINTER 0xC0
#define TYPE_A 1
#define CLASS_IN 1

#define FLAG_RESPONSE 0x8000
#define FLAG_WANT_RECURSION 0x0100
#define OPCODE_MASK 0x7800
#define RCODE_MASK 0x000F
#define RCODE_NO_NAME 3

static uint16_t get16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static void put16(uint8_t *p, const uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value & 0xFF;
}

size_t dns_query(uint8_t *out, const uint16_t id, const char *name)
{
    uint8_t *p = out + HEADER_BYTES;
    size_t len = strlen(name);

    // The dot at the end of a full name says nothing more
    if ((len > 0) && (name[len - 1] == '.'))
        len--;
    if ((len == 0) || (len > DNS_NAME_MAX))
        return 0;

    memset(out, 0x00, HEADER_BYTES);
    put16(out, id);
    put16(out + 2, FLAG_WANT_RECURSION);
    put16(out + 4, 1); // Questions

    const char *end = name + len;
    while (name < end) {
        const char *dot = (const char *)memchr(name, '.', end - name);
        const size_t label = ((dot != NULL) ? dot : end) - name;
        if ((label == 0) || (label > LABEL_MAX))
            return 0;
        *p++ = label;
        memcpy(p, name, label);
        p += label;
        name += label + 1;
    }
    *p++ = 0;
    put16(p, TYPE_A);
    put16(p + 2, CLASS_IN);

    return (p + QUESTION_TAIL) - out;
}

/*
 * What follows a name, without looking where a pointer leads; NULL if the
 * message ends before.
 */
static const uint8_t *skipName(const uint8_t *p, const uint8_t *end)
{
    while (p < end) {
        const uint8_t len = *p;

        if ((len & POINTER) == POINTER)
            return ((end - p) >= 2) ? (p + 2) : NULL;
        if ((len & POINTER) != 0)
            return NULL;
        if (len == 0)
            return p + 1;
        if ((end - p) <= len)
            return NULL;
        p += len + 1;
    }

    return NULL;
}

int dns_answer(const uint8_t *msg, const size_t len, const uint16_t id,
               const char *name, uint32_t *ip)
{
    uint8_t question[DNS_QUERY_MAX];
    const uint8_t *end = msg + len;
    const size_t asked = dns_query(question, id, name);

    if ((asked == 0) || (len < asked) || (get16(msg) != id)
        || (get16(msg + 4) != 1))
        return -EBADMSG;

    // The question comes back, which a guess would have to know too. The
    // lengths of the labels are no letters, so any case may be ignored
    const uint16_t flags = get16(msg + 2);
    const uint8_t *p = msg + asked;
    for (size_t i = HEADER_BYTES; i < asked; i++) {
        if (strncasecmp((const char *)question + i, (const char *)msg + i, 1)
            != 0)
            return -EBADMSG;
    }
    if (((flags & FLAG_RESPONSE) == 0) || ((flags & OPCODE_MASK) != 0))
        return -EBADMSG;
    if ((flags & RCODE_MASK) == RCODE_NO_NAME)
        return -ENOENT;
    if ((flags & RCODE_MASK) != 0)
        return -EIO;

    // Other names come first when this one is only another name for them
    for (uint16_t left = get16(msg + 6); left > 0; left--) {
        p = skipName(p, end);
        if ((p == NULL) || ((end - p) < RECORD_BYTES))
            return -EIO;
        const uint16_t size = get16(p + 8);
        const bool isAddress = (get16(p) == TYPE_A)
                            && (get16(p + 2) == CLASS_IN) && (size == 4);
        p += RECORD_BYTES;
        if ((end - p) < size)
            return -EIO;
        if (isAddress) {
            *ip = ((uint32_t)get16(p) << 16) | get16(p + 2);
            return 0;
        }
        p += size;
    }

    return -ENOENT;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_H
#define HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/net_auth.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The parts of an HTTP server that know neither the radio nor a connection:
 * building pages, taking requests apart (RFC 9110, 9112) and Digest
 * authentication (RFC 7616). No heap.
 */

/**
 * A page, or a part of one, being written to a buffer.
 */
struct httpText {
    char *buf;
    size_t size;
    size_t len;
    bool full;   ///< Something did not fit, and was left out.
    size_t skip; ///< Bytes to leave out first: they were sent before.
};

/**
 * Add text as it is. Of one too long for the rest of the buffer the start is
 * added.
 *
 * @param t: the page.
 * @param text: the text.
 */
void http_put(struct httpText *t, const char *text);

/**
 * Add formatted text as it is: for our own words and numbers, not for texts
 * from elsewhere. Without floating point.
 *
 * @param t: the page.
 * @param format: as for printf().
 */
void http_printf(struct httpText *t, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/**
 * Add a text from anywhere, between tags or in a quoted attribute: it stays
 * a text. Control characters become spaces.
 *
 * @param t: the page.
 * @param text: the text.
 */
void http_putEscaped(struct httpText *t, const char *text);

/**
 * Add a text from anywhere to a JSON string, without the quotes.
 *
 * @param t: the page.
 * @param text: the text.
 */
void http_putJson(struct httpText *t, const char *text);

/**
 * Add a text from anywhere as part of a URL path or a query.
 *
 * @param t: the page.
 * @param text: the text.
 */
void http_putUrl(struct httpText *t, const char *text);

/**
 * @param ch: a character.
 * @return its value as a hexadecimal digit, or -1.
 */
int http_hexDigit(const char ch);

/**
 * Undo the percent encoding.
 *
 * @param out: the text, NUL terminated; may be the input.
 * @param size: size of out.
 * @param in: encoded text.
 * @param len: its length.
 * @param form: "+" is a space.
 * @return bytes of the text, or -EINVAL for a broken encoding, a control
 * character or a text too long.
 */
int http_decode(char *out, const size_t size, const char *in, const size_t len,
                const bool form);

/**
 * Find a value in a query or a form.
 *
 * @param form: "name=value&name=value".
 * @param len: its length.
 * @param name: name of the value.
 * @param out: the value, NUL terminated, "" without one.
 * @param size: size of out.
 * @return bytes of the value, -ENOENT, or as http_decode().
 */
int http_formValue(const char *form, const size_t len, const char *name,
                   char *out, const size_t size);

/**
 * Make a text of a stranger fit to be kept and shown to others: without
 * control characters, broken UTF-8, and characters that are not seen or turn
 * the direction of the text; without spaces at its ends.
 *
 * @param text: the text, NUL terminated, changed in place.
 * @param max: bytes kept at most; no character is cut in two.
 * @return its length.
 */
size_t http_clean(char *text, const size_t max);

/**
 * Whether a header line has this name.
 *
 * @param line: the line, NUL terminated.
 * @param name: the name, any case.
 * @return its value without the space around it, NULL for another name.
 */
char *http_header(char *line, const char *name);

/*
 * Digest authentication
 */

#define HTTP_HASH_SIZE 65  ///< A SHA-256 hash in digits, with the NUL.
#define HTTP_REALM "OpenRTX"
#define HTTP_NONCE_SIZE 33 ///< A nonce, with the NUL.
#define HTTP_NONCES 4      ///< Nonces in use at a time.

/**
 * Write bytes as hexadecimal digits.
 *
 * @param out: 2 * len + 1 characters, filled.
 * @param data: the bytes.
 * @param len: how many.
 */
void http_hex(char *out, const uint8_t *data, const size_t len);

/**
 * Hash texts as Digest does, RFC 7616, 3.4.1: SHA-256 of them all with ":"
 * between.
 *
 * @param out: HTTP_HASH_SIZE characters, filled.
 * @param texts: the texts.
 * @param count: how many.
 */
void http_hash(char *out, const char *const *texts, const size_t count);

/**
 * Take the next parameter of a challenge or of credentials, name=value or
 * name="value", with commas between.
 *
 * @param text: the text, changed; moved behind the parameter.
 * @param value: receives the value.
 * @return its name, NULL if there is none.
 */
char *http_parameter(char **text, char **value);

/**
 * What came of the credentials of a request.
 */
enum httpAuthResult {
    HTTP_AUTH_NONE = 0, ///< There were none that make sense.
    HTTP_AUTH_OK,
    HTTP_AUTH_READ,     ///< Right password, but the one that only reads.
    HTTP_AUTH_WRONG,    ///< Wrong password.
    HTTP_AUTH_STALE,    ///< Right password, but the nonce is old or repeated.
    HTTP_AUTH_WAIT,     ///< Too many wrong ones: not looked at.
};

/**
 * A nonce with which someone proved the password.
 */
struct httpNonce {
    uint32_t serial;
    uint32_t count; ///< Highest nc received.
    uint32_t seen;  ///< Bit n: nc count - n was received.
};

/**
 * State of the authentication.
 */
struct httpAuth {
    struct netAuthLimit limit;
    uint32_t secret[4]; ///< Marks the nonces as ours.
    uint32_t serial;    ///< Of the last nonce given out.
    uint32_t floor;     ///< Nonces up to this one are not taken any more.
    struct httpNonce used[HTTP_NONCES];
};

/**
 * Set up.
 *
 * @param a: the state.
 * @param random: a source of random numbers no one can predict.
 */
void httpAuth_init(struct httpAuth *a, uint32_t (*random)(void));

/**
 * Make a nonce for a challenge.
 *
 * @param a: the state.
 * @param now: tick, ms.
 * @param out: HTTP_NONCE_SIZE bytes, filled.
 */
void httpAuth_nonce(struct httpAuth *a, const uint32_t now, char *out);

/**
 * Check the credentials of a request.
 *
 * @param a: the state.
 * @param passwords: the passwords, the full one not empty.
 * @param method: method of the request.
 * @param target: its target, as sent.
 * @param value: value of the Authorization header, changed in place.
 * @param now: tick, ms.
 * @return enum httpAuthResult.
 */
uint8_t httpAuth_check(struct httpAuth *a, const struct netPasswords *passwords,
                       const char *method, const char *target, char *value,
                       const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // HTTP_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/http.h"
#include "core/url.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The browser's side of HTTP/1.1 (RFC 9110, 9112) with Digest credentials of
 * SHA-256 (RFC 7616): texts and bytes only, no network and no heap. The
 * server's side is http_server.c.
 */

#define HTTP_LINE_SIZE 256     ///< A longer header line is cut.
#define HTTP_CHALLENGE_SIZE 72 ///< Texts of a challenge, with the NUL.
#define HTTP_LOGIN_SIZE 25     ///< User name and password, with the NUL.

/**
 * What a reply is made of.
 */
enum httpContent {
    HTTP_CONTENT_OTHER = 0, ///< Nothing to show.
    HTTP_CONTENT_HTML,
    HTTP_CONTENT_TEXT,
};

/**
 * What a server asks a password with.
 */
enum httpScheme {
    HTTP_SCHEME_NONE = 0,
    HTTP_SCHEME_DIGEST, ///< Digest with SHA-256.
    HTTP_SCHEME_OTHER,  ///< One that shows the password, or a weak one.
};

/**
 * The challenge of a server, RFC 7616, 3.3.
 */
struct httpChallenge {
    char realm[HTTP_CHALLENGE_SIZE];
    char nonce[HTTP_CHALLENGE_SIZE];
    char opaque[HTTP_CHALLENGE_SIZE];
    uint32_t count; ///< Requests made with this nonce.
    uint8_t scheme; ///< enum httpScheme.
    bool stale;     ///< The password was right, the nonce too old.
};

/**
 * A reply being read.
 */
struct httpReply {
    struct httpChallenge challenge;
    uint32_t left;   ///< Bytes of the body, or of the chunk, still to come.
    uint16_t status; ///< Status code, 0 before there is one.
    uint16_t lineLen;
    uint8_t content; ///< enum httpContent.
    uint8_t part;    ///< Part of the reply, enum httpPart in http_client.c.
    bool bodyBegun;  ///< The head is over: status and the rest are known.
    bool done;       ///< All of it has come.
    bool broken;     ///< It is not HTTP: nothing more is read.
    bool chunked;
    bool sized;      ///< With a Content-Length.
    bool cut;        ///< The line was longer than its place.
    char location[URL_SIZE]; ///< Where to look instead, as sent; "" for one
                             ///< too long.
    char line[HTTP_LINE_SIZE];
};

/**
 * Who asks.
 */
struct httpLogin {
    char user[HTTP_LOGIN_SIZE];
    char password[HTTP_LOGIN_SIZE];
};

/**
 * Get ready for a reply.
 *
 * @param r: the reply.
 */
void httpReply_init(struct httpReply *r);

/**
 * Take bytes from the network. The bytes of the body among them are left at
 * the start of the buffer.
 *
 * @param r: the reply.
 * @param data: the bytes, changed.
 * @param len: how many.
 * @return bytes of the body.
 */
size_t httpReply_take(struct httpReply *r, uint8_t *data, const size_t len);

/**
 * The server has closed the connection.
 *
 * @param r: the reply, done if that is its end.
 */
void httpReply_end(struct httpReply *r);

/**
 * A request to write.
 */
struct httpRequest {
    const char *url;  ///< http address of url_resolve().
    const char *host; ///< What to call the host, NULL for its name in url.
    const char *form; ///< The form to send with POST, NULL for GET.
    const struct httpLogin *login;   ///< Credentials, NULL for none.
    struct httpChallenge *challenge; ///< What they answer; counted.
    uint32_t random[4];              ///< Of this request, nobody can guess it.
};

/**
 * Write a request.
 *
 * @param r: the request.
 * @param out: its text, without a NUL.
 * @param size: size of out.
 * @return its length, 0 if it does not fit.
 */
size_t httpClient_request(const struct httpRequest *r, char *out,
                          const size_t size);

#ifdef __cplusplus
}
#endif

#endif // HTTP_CLIENT_H

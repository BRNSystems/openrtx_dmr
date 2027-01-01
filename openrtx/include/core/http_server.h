/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/http.h"
#include "core/http_pages.h"
#include "core/script_page.h"
#include "core/tcp.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The web server of the radio, docs/specs/net-services.md, Pages: one
 * request for each connection, answered block by block. It decides who gets
 * what; the pages themselves are those of core/http_pages.h.
 */

#define HTTP_TARGET_MAX 192 ///< Longest target of a request.
#define HTTP_FORM_MAX 400   ///< Longest form.
#define HTTP_EDIT_MAX 16000 ///< The same of the editor, kept on the heap.

/**
 * A request and where its answer is.
 */
struct httpConn {
    const struct httpRoute *route; ///< The page, or NULL.
    char *form;       ///< A long form, or NULL: then it is in the TCP buffer.
    uint32_t since;   ///< When the request started.
    uint32_t step;    ///< Part of the page to send next.
    uint32_t offset;  ///< Bytes of the file, or of the step, already sent.
    uint32_t size;    ///< Of the file.
    uint32_t cursor;  ///< Of httpPage.
    uint32_t number;  ///< Of httpPage.
    uint32_t first;   ///< First row of the page.
    uint16_t status;  ///< Of the answer, 0 while there is none.
    uint16_t bodyLen; ///< Of the form.
    uint16_t formLen; ///< Bytes of a long one received.
    uint8_t state;    ///< enum httpState, in the source.
    uint8_t content;  ///< enum httpContent, in the source.
    uint8_t method;   ///< enum httpMethod, in the source.
    uint8_t auth;     ///< enum httpAuthResult.
    uint8_t query;    ///< Where the query starts in target.
    uint8_t hostOk : 1,    ///< The request is for this radio.
            originBad : 1, ///< It comes from the page of someone else.
            skipping : 1,  ///< In a header line too long.
            headerSent : 1,
            rowsOnly : 1,  ///< For the script of the page.
            rowsOver : 1,  ///< What is after the rows is left.
            _reserved : 2;
    char target[HTTP_TARGET_MAX + 1]; ///< In the end the decoded path.
};

/**
 * The server.
 */
struct httpServer {
    struct httpAuth auth;
    struct httpConn conns[TCP_CONNS];
    struct scriptPage *script;         ///< The script writing a page, or NULL.
    const struct httpConn *scriptOf;   ///< For whom.
    struct scriptError scriptError;    ///< Why the last one did not start.
    char token[HTTP_TOKEN_SIZE]; ///< Proves that a form is one of ours.
    char guest[HTTP_TOKEN_SIZE]; ///< The same in the forms for guests.
    uint32_t ip;                 ///< Own address.
    bool air;                    ///< Asked by radio: short pages, slowly.
};

/**
 * Set up.
 *
 * @param h: the server.
 * @param random: a source of random numbers no one can predict.
 * @param ip: own address.
 * @param air: the network is a radio channel.
 */
void httpServer_init(struct httpServer *h, uint32_t (*random)(void),
                     const uint32_t ip, const bool air);

/**
 * Free what a connection holds, if it holds anything. To be called when it
 * is gone.
 *
 * @param h: the server.
 * @param index: number of the connection.
 */
void httpServer_drop(struct httpServer *h, const size_t index);

/**
 * A step of a connection. It takes the lock only where it touches the
 * connection, not while it reads files or runs a command.
 *
 * @param h: the server.
 * @param index: number of the connection.
 * @param c: the connection, open.
 * @param mutex: the lock of the connection.
 * @param now: tick, ms.
 * @return true if there is more to do at once.
 */
bool httpServer_run(struct httpServer *h, const size_t index,
                    struct tcpConn *c, pthread_mutex_t *mutex,
                    const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // HTTP_SERVER_H

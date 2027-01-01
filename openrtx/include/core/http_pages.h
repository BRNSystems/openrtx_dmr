/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_PAGES_H
#define HTTP_PAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/http.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The pages of the radio's web server, docs/specs/net-services.md, Pages. A
 * page is made row by row, as many as fit in a block, whenever the
 * connection can take the next one; nothing of it is kept.
 */

#define HTTP_TOKEN_SIZE 17 ///< Token of the forms, with the NUL.
#define HTTP_ROOT "/www"   ///< Directory of the user's own pages.
#define HTTP_PAGE_ROWS 20  ///< Rows of a list, then a link to the next.

/**
 * What a row needs to know.
 */
struct httpPage {
    const struct httpRoute *route;
    const char *path;  ///< With httpRoute.root, the directory listed.
    const char *query; ///< Of the request, encoded.
    const char *token; ///< For the forms.
    uint32_t cursor;   ///< For the page: 0 at first, then what it left.
    uint32_t number;   ///< As cursor.
    uint32_t since;    ///< Tick when the request came; a row is made again
                       ///< if it did not fit.
    uint32_t now;      ///< Tick, ms.
    bool air;          ///< Asked by radio: short.
    bool full;         ///< What needs the password may be shown.
    bool changes;      ///< Forms are of use.
    bool owner;        ///< Who asks proved the password.
    bool writes;       ///< Who asks may write in the chat and on the board.
};

/**
 * A page.
 */
struct httpRoute {
    const char *path;  ///< Below "/radio/".
    const char *title; ///< Also of the link to it; NULL: no link.
    const char *root;  ///< Its files are below this directory, or NULL.
    /**
     * Write a row.
     *
     * @param page: the page.
     * @param index: number of the row, from 0.
     * @param t: where to.
     * @return false after the last row.
     */
    bool (*row)(struct httpPage *page, const uint32_t index,
                struct httpText *t);
    uint8_t item; ///< Shown if allowed, enum netPage; NET_PAGE_NUM: always.
    bool isPrivate; ///< Never without a password.
    bool isTable;   ///< The rows are of a table.
    bool isList;    ///< Some rows, then a link to more; so is each table.
    bool isJson;    ///< No HTML around the rows.
    bool isText;    ///< As isJson, but plain text.
    bool posts;     ///< It takes POST.
    bool guests;    ///< Open as enum netWrite says, not settings_t.netChange.
    bool ownQuery;  ///< The row function reads the query, also "n".
    bool images;    ///< It shows pictures of the radio.
    bool edits;     ///< The editor: as settings_t.netEdit says, not by radio,
                    ///< and its forms are long.
    uint8_t script; ///< enum httpScript, not by radio.
};

/**
 * Find the page of a path.
 *
 * @param path: decoded path, below "/radio/".
 * @return the page: the path is its own, or below it if it has a root. NULL
 * without one.
 */
const struct httpRoute *httpPages_find(const char *path);

/**
 * @param item: enum netPage.
 * @return true if the user allows the web page to show it.
 */
bool httpPages_allowed(const uint8_t item);

/**
 * @param item: enum netPage.
 * @return true if it is never shown without a password.
 */
bool httpPages_isPrivate(const uint8_t item);

/**
 * A row of the page on the state of the radio, also shown at "/".
 *
 * @return the page.
 */
const struct httpRoute *httpPages_status(void);

/**
 * Take a form.
 *
 * @param page: the page it was sent to, with httpRoute.posts; without path.
 * @param form: the form, encoded.
 * @param len: its length.
 * @return 0 or a negative errno value.
 */
int httpPages_post(const struct httpPage *page, const char *form,
                   const size_t len);

/**
 * Count a visit of the first page, if the page about the radio is on.
 */
void httpPages_visit(void);

/**
 * Do what goes on between the requests. To be called in each round of the
 * services.
 *
 * @param now: tick, ms.
 */
void httpPages_run(const uint32_t now);

/**
 * There is no network any more, or the radio is switched off: free the
 * memory of the pages and write what waits.
 */
void httpPages_close(void);

#ifdef __cplusplus
}
#endif

#endif // HTTP_PAGES_H

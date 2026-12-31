/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BROWSER_H
#define BROWSER_H

#include <stdbool.h>
#include <stdint.h>

#include "core/html_text.h"
#include "core/url.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The text browser without its screen (docs/specs/net-clients.md, Browser):
 * it loads a page over netSocket_*() or from the volume and has its text.
 * One thread calls all of it. The memory, 6.5 KB, is on the heap while it is
 * open.
 *
 * By radio each page is transmitted for: only a key of the user calls the
 * functions that load one.
 */

/**
 * What the browser does.
 */
enum browserState {
    BROWSER_EMPTY = 0, ///< No page yet.
    BROWSER_LOADING,
    BROWSER_SHOWN,
    BROWSER_LOGIN,  ///< The page needs browser_login().
    BROWSER_FAILED, ///< See note.
};

struct browserView {
    const struct htmlText *page;
    const char *url;  ///< Address of the page, "" without one.
    const char *note; ///< Something to say about it, NULL for nothing.
    uint32_t bytes;   ///< Received so far.
    uint16_t status;  ///< HTTP status, 0 without one.
    uint8_t state;    ///< enum browserState.
    bool canGoBack;
    bool limited;     ///< Waits for its share of time on the air.
};

/**
 * Open the browser. The connection is opened with the first page.
 *
 * @param link: enum netLink to reach the network by.
 * @return 0, -EBUSY or -ENOMEM.
 */
int browser_open(const uint8_t link);

/**
 * Close it and its connection.
 */
void browser_close(void);

/**
 * Load a typed address, or a bookmark.
 *
 * @param address: the address.
 */
void browser_go(const char *address);

/**
 * Follow a link, or send a form.
 *
 * @param item: number of the item on the page, one of its texts.
 */
void browser_follow(const uint8_t item);

/**
 * Load the page before, if there is one.
 */
void browser_back(void);

/**
 * Load the page again.
 *
 * @param next: with the text that follows what is shown, else from its start.
 */
void browser_again(const bool next);

/**
 * Stop loading.
 */
void browser_stop(void);

/**
 * Give the user and the password a page asked for, and load it again. They
 * are kept for its server while the browser is open.
 *
 * @param user: name of the user.
 * @param password: the password.
 */
void browser_login(const char *user, const char *password);

/**
 * Change what is typed in a field.
 *
 * @param item: number of the item.
 * @return HTML_FIELD_SIZE characters, NULL if it is no field.
 */
char *browser_field(const uint8_t item);

/**
 * Go on loading. Called every few ms.
 *
 * @param now: tick, ms.
 * @return true if there is something new to show.
 */
bool browser_poll(const uint32_t now);

/**
 * @param view: filled; valid up to the next call of another function.
 */
void browser_view(struct browserView *view);

/*
 * Bookmarks: lines "ADDRESS NAME" of a file
 */

#define BOOKMARKS_FILE "/config/bookmarks.txt"
#define BOOKMARKS_MAX 16
#define BOOKMARK_NAME_SIZE 24

/**
 * Read a bookmark.
 *
 * @param index: which one.
 * @param url: URL_SIZE characters, filled.
 * @param name: BOOKMARK_NAME_SIZE characters, filled: the address without a
 * name.
 * @return false if there are fewer.
 */
bool bookmarks_get(const uint8_t index, char *url, char *name);

/**
 * Add a bookmark at the end.
 *
 * @param url: its address.
 * @param name: its name.
 * @return 0, -ENOSPC with BOOKMARKS_MAX, or of the file system.
 */
int bookmarks_add(const char *url, const char *name);

/**
 * Remove a bookmark.
 *
 * @param index: which one.
 * @return 0, -ENOENT, or of the file system.
 */
int bookmarks_remove(const uint8_t index);

#ifdef __cplusplus
}
#endif

#endif // BROWSER_H

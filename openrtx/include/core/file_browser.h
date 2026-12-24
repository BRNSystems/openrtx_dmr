/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILE_BROWSER_H
#define FILE_BROWSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/fs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the file browser screen needs besides drawing: a directory read a
 * page at a time, sizes and errors as text, and the text viewer's page
 * layout. See docs/specs/flash-files.md, "File browser". Every function that
 * touches the volume opens and closes what it uses before it returns.
 */

#define FBROWSER_SIZE_TEXT 12  ///< Bytes for fbrowser_sizeText(), with NUL.
#define FBROWSER_ERROR_TEXT 16 ///< Bytes for fbrowser_errorText(), with NUL.

/**
 * Callback of fbrowser_pageBreak(): whether the first count characters of a
 * text fit a page.
 *
 * @param text: the text, NUL terminated past count.
 * @param count: characters to lay out.
 * @param arg: the caller's argument.
 * @return true if they fit.
 */
typedef bool (*fbrowserFit)(const char *text, size_t count, void *arg);

/**
 * Count the entries of a directory.
 *
 * @param path: absolute path of the directory.
 * @return entries, up to UINT16_MAX, or a negative errno value.
 */
int fbrowser_count(const char *path);

/**
 * Read a page of a directory's entries.
 *
 * @param path: absolute path of the directory.
 * @param first: index of the first entry of the page.
 * @param rows: filled with the entries.
 * @param max: entries rows holds.
 * @return entries read, 0 past the end, or a negative errno value.
 */
int fbrowser_readPage(const char *path, const uint16_t first,
                      struct fsInfo *rows, const uint8_t max);

/**
 * @param selected: index of the selected entry.
 * @param rows: rows of a page, at least 1.
 * @return index of the first entry of the page holding selected.
 */
uint16_t fbrowser_pageFirst(const uint16_t selected, const uint8_t rows);

/**
 * A size as short text: "512 B", "1.5 KB", "12 KB", "1.9 MB", "15 MB"
 * (1 KB = 1024 B, cut, not rounded).
 *
 * @param buf: destination, FBROWSER_SIZE_TEXT bytes.
 * @param bytes: the size.
 */
void fbrowser_sizeText(char *buf, const uint32_t bytes);

/**
 * Free space of the volume.
 *
 * @param bytes: set to the free bytes on success.
 * @return 0 on success, a negative errno value otherwise.
 */
int fbrowser_freeBytes(uint32_t *bytes);

/**
 * A file system error as short text for the screen: "Not found", "Not
 * empty", "Name exists", "Bad name", "Name too long", "No space", "I/O
 * error", "No file system", or "Error -<n>".
 *
 * @param buf: destination, FBROWSER_ERROR_TEXT bytes.
 * @param err: negative errno value.
 */
void fbrowser_errorText(char *buf, const int err);

/**
 * Rename a file or directory, refusing to replace an existing one.
 *
 * @param oldPath: absolute path.
 * @param newPath: absolute path; its last component is checked with
 * fspath_checkName().
 * @return 0 on success, -EEXIST if newPath exists, the errors of
 * fspath_checkName() and fs_rename() otherwise.
 */
int fbrowser_rename(const char *oldPath, const char *newPath);

/**
 * Make a chunk of a file printable, in place, keeping its length: newlines
 * stay, a CR or a tab becomes a space, any other byte outside printable
 * ASCII becomes '.'. Terminates it with a NUL at len.
 *
 * @param text: the chunk, len + 1 bytes.
 * @param len: bytes of the chunk.
 */
void fbrowser_sanitize(char *text, const size_t len);

/**
 * Where a page of text ends: the most characters that fit, moved back after
 * the last newline or space that fits when the text goes on past them (in
 * the chunk, or in the file when more is set). A word longer than the page
 * is cut. At least one character when len > 0, so a viewer always moves on.
 *
 * @param text: the chunk, NUL terminated at len.
 * @param len: characters of the chunk.
 * @param more: the file goes on after the chunk.
 * @param fits: whether a count of characters fits the page; it must be
 * monotonic.
 * @param arg: passed to fits.
 * @return characters of the page.
 */
size_t fbrowser_pageBreak(const char *text, const size_t len, const bool more,
                          fbrowserFit fits, void *arg);

/**
 * @param text: a chunk read from the middle of a file.
 * @param len: characters of the chunk.
 * @return index after its first newline, or 0 if it has none.
 */
size_t fbrowser_skipLine(const char *text, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // FILE_BROWSER_H

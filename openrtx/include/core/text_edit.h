/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TEXT_EDIT_H
#define TEXT_EDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A text being edited at a cursor, typed with the multi-tap keypad: a key
 * pressed again before the timeout replaces the character it just typed
 * with its next symbol. No display, no file system: the file editor of
 * the file browser keeps the buffer and draws it.
 */
struct textEdit {
    char *buf;         ///< The text, NUL terminated.
    long long lastTap; ///< Time of the last multi-tap key, ms.
    size_t len;        ///< Characters in buf.
    size_t cap;        ///< Characters buf holds, without the NUL.
    size_t cursor;     ///< Where the next character goes, 0 to len.
    uint8_t lastKey;   ///< Key of the last multi-tap, UINT8_MAX none.
    uint8_t symbol;    ///< Symbol of that key typed last.
    bool dirty;        ///< Changed since textedit_init() or saved.
};

/**
 * Start editing a text, the cursor at its start.
 *
 * @param te: the editor.
 * @param buf: the text, room for cap + 1 bytes; buf[len] is set to NUL.
 * @param len: characters in buf.
 * @param cap: characters buf may hold.
 */
void textedit_init(struct textEdit *te, char *buf, const size_t len,
                   const size_t cap);

/**
 * Insert a character at the cursor and move past it.
 *
 * @return 0, or -ENOSPC when the text is full.
 */
int textedit_insert(struct textEdit *te, const char c);

/**
 * A multi-tap key: the same key again within timeoutMs cycles the
 * character just typed through the key's symbols, any other one inserts
 * the key's first symbol.
 *
 * @param te: the editor.
 * @param key: the key, an index for the caller's table.
 * @param symbols: the key's symbols, at least one.
 * @param now: current time, ms.
 * @param timeoutMs: longest time between two taps of one character.
 * @return 0, or -ENOSPC.
 */
int textedit_tap(struct textEdit *te, const uint8_t key, const char *symbols,
                 const long long now, const uint32_t timeoutMs);

/**
 * End the character being tapped, so the next tap of its key inserts.
 */
void textedit_commit(struct textEdit *te);

/**
 * Remove the character before the cursor.
 */
void textedit_backspace(struct textEdit *te);

/**
 * Move the cursor one character left or right.
 *
 * @param te: the editor.
 * @param right: towards the end.
 */
void textedit_move(struct textEdit *te, const bool right);

/**
 * Move the cursor to the line above or below, at the same column or at the
 * end of a shorter line. Lines end at '\n'.
 *
 * @param te: the editor.
 * @param down: to the next line.
 */
void textedit_moveLine(struct textEdit *te, const bool down);

/**
 * @param te: the editor.
 * @param pos: an offset in the text.
 * @return the offset of the start of the line holding pos.
 */
size_t textedit_lineStart(const struct textEdit *te, const size_t pos);

#ifdef __cplusplus
}
#endif

#endif // TEXT_EDIT_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <string.h>
#include "core/text_edit.h"

#define NO_KEY UINT8_MAX

void textedit_init(struct textEdit *te, char *buf, const size_t len,
                   const size_t cap)
{
    te->buf = buf;
    te->len = len;
    te->cap = cap;
    te->cursor = 0;
    te->lastKey = NO_KEY;
    te->symbol = 0;
    te->lastTap = 0;
    te->dirty = false;
    buf[len] = '\0';
}

int textedit_insert(struct textEdit *te, const char c)
{
    if (te->len >= te->cap)
        return -ENOSPC;

    char *at = te->buf + te->cursor;
    memmove(at + 1, at, te->len - te->cursor + 1);
    *at = c;
    te->len++;
    te->cursor++;
    te->dirty = true;

    return 0;
}

int textedit_tap(struct textEdit *te, const uint8_t key, const char *symbols,
                 const long long now, const uint32_t timeoutMs)
{
    const size_t count = strlen(symbols);
    const bool again = (key == te->lastKey) && (te->cursor > 0)
                    && ((now - te->lastTap) < (long long)timeoutMs);

    te->lastTap = now;
    if (again) {
        te->symbol = (uint8_t)((te->symbol + 1) % count);
        te->buf[te->cursor - 1] = symbols[te->symbol];
        te->dirty = true;
        return 0;
    }

    te->lastKey = key;
    te->symbol = 0;
    int ret = textedit_insert(te, symbols[0]);
    if (ret < 0)
        te->lastKey = NO_KEY;

    return ret;
}

void textedit_commit(struct textEdit *te)
{
    te->lastKey = NO_KEY;
}

void textedit_backspace(struct textEdit *te)
{
    textedit_commit(te);
    if (te->cursor == 0)
        return;

    char *at = te->buf + te->cursor;
    memmove(at - 1, at, te->len - te->cursor + 1);
    te->cursor--;
    te->len--;
    te->dirty = true;
}

void textedit_move(struct textEdit *te, const bool right)
{
    textedit_commit(te);
    if (right && (te->cursor < te->len))
        te->cursor++;
    else if (!right && (te->cursor > 0))
        te->cursor--;
}

size_t textedit_lineStart(const struct textEdit *te, const size_t pos)
{
    size_t start = pos;

    while ((start > 0) && (te->buf[start - 1] != '\n'))
        start--;

    return start;
}

/*
 * The end of the line starting at start: its '\n', or the end of the text.
 */
static size_t lineEnd(const struct textEdit *te, const size_t start)
{
    const char *nl = memchr(te->buf + start, '\n', te->len - start);

    return (nl != NULL) ? (size_t)(nl - te->buf) : te->len;
}

void textedit_moveLine(struct textEdit *te, const bool down)
{
    textedit_commit(te);

    const size_t start = textedit_lineStart(te, te->cursor);
    const size_t column = te->cursor - start;
    size_t target;

    if (down) {
        const size_t end = lineEnd(te, start);
        if (end >= te->len) {
            te->cursor = te->len;
            return;
        }
        target = end + 1;
    } else {
        if (start == 0) {
            te->cursor = 0;
            return;
        }
        target = textedit_lineStart(te, start - 1);
    }

    const size_t targetEnd = lineEnd(te, target);
    te->cursor = ((target + column) < targetEnd) ? (target + column) :
                                                   targetEnd;
}

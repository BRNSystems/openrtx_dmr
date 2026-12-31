/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_console.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define LINE_SIZE 161
#define ESC '\x1B'
#define BEL '\x07'
#define ANSWERS_MAX 40 ///< More refusals than there are options in use.

/**
 * In an escape sequence, ECMA-48, 5.4 and 8.3.89.
 */
enum consoleState { CONSOLE_TEXT = 0, CONSOLE_ESC, CONSOLE_CSI, CONSOLE_OSC };

enum telnetState {
    TELNET_TEXT = 0,
    TELNET_IAC,
    TELNET_OPTION,
    TELNET_SUB,
    TELNET_SUB_IAC
};

// RFC 854
enum telnetCommand {
    TELNET_SE = 240,
    TELNET_SB = 250,
    TELNET_WILL,
    TELNET_WONT,
    TELNET_DO,
    TELNET_DONT,
    TELNET_IAC_BYTE,
};

/*
 * Forget the oldest lines: a quarter of the text, up to the end of a line.
 */
static void makeRoom(struct netConsole *c)
{
    size_t cut = NET_CONSOLE_SIZE / 4;
    const char *end = memchr(c->text + cut, '\n', c->len - cut);

    if (end != NULL)
        cut = end - c->text + 1;
    c->len -= cut;
    memmove(c->text, c->text + cut, c->len);
}

static void append(struct netConsole *c, const char ch)
{
    if (c->len >= (NET_CONSOLE_SIZE - 1))
        makeRoom(c);
    c->text[c->len++] = ch;
    c->text[c->len] = '\0';
}

static void putText(struct netConsole *c, const char ch)
{
    const uint8_t byte = ch;

    if (ch == ESC) {
        c->state = CONSOLE_ESC;
    } else if ((ch == '\n') || ((ch >= ' ') && (ch <= '~'))) {
        append(c, ch);
    } else if (ch == '\t') {
        append(c, ' ');
    } else if (ch == '\b') {
        if ((c->len > 0) && (c->text[c->len - 1] != '\n'))
            c->text[--c->len] = '\0';
    } else if (byte >= 0xC0) {
        // One mark for a character of several bytes
        append(c, '?');
    }
}

void netConsole_put(struct netConsole *c, const char ch)
{
    switch (c->state) {
        case CONSOLE_ESC:
            c->state = (ch == '[') ? CONSOLE_CSI :
                       (ch == ']') ? CONSOLE_OSC :
                                     CONSOLE_TEXT;
            break;
        case CONSOLE_CSI:
            // A line end means that it was none
            if ((ch == '\n') || ((ch >= '@') && (ch <= '~')))
                c->state = CONSOLE_TEXT;
            break;
        case CONSOLE_OSC:
            if (ch == ESC)
                c->state = CONSOLE_ESC;
            else if ((ch == BEL) || (ch == '\n'))
                c->state = CONSOLE_TEXT;
            break;
        case CONSOLE_TEXT:
        default:
            putText(c, ch);
            break;
    }
}

void netConsole_line(struct netConsole *c, const char *format, ...)
{
    char line[LINE_SIZE];
    va_list args;

    va_start(args, format);
    vsniprintf(line, sizeof(line), format, args);
    va_end(args);

    c->state = CONSOLE_TEXT;
    if ((c->len > 0) && (c->text[c->len - 1] != '\n'))
        append(c, '\n');
    // It may hold a text from the network
    for (const char *p = line; *p != '\0'; p++) {
        if (*p != '\n')
            netConsole_put(c, *p);
    }
    c->state = CONSOLE_TEXT;
    append(c, '\n');
}

bool netOutput_put(struct netOutput *out, const void *data, const size_t len)
{
    if (len > (size_t)(NET_OUTPUT_SIZE - out->len))
        return false;

    memcpy(out->buf + out->len, data, len);
    out->len += len;
    return true;
}

bool netOutput_line(struct netOutput *out, const char *format, ...)
{
    // Written in place, as the stacks are small
    char *line = out->buf + out->len;
    const size_t room = NET_OUTPUT_SIZE - out->len;
    va_list args;

    va_start(args, format);
    const int len = vsniprintf(line, room, format, args);
    va_end(args);
    if ((len < 0) || (((size_t)len + 2) > room))
        return false;

    memcpy(line + len, "\r\n", 2);
    out->len += len + 2;
    return true;
}

/*
 * Refuse an option: what the other side would do, and what we should do.
 * That it will not, or that we should not, needs no answer: it is so.
 */
static void refuse(struct telnet *t, const uint8_t option,
                   struct netOutput *out)
{
    const bool will = (t->command == TELNET_WILL);
    const uint8_t answer[] = { TELNET_IAC_BYTE,
                               will ? TELNET_DONT : TELNET_WONT, option };

    if (!will && (t->command != TELNET_DO))
        return;
    // Someone who asks again and again gets no answer: it may be on the air
    if (t->answers == ANSWERS_MAX)
        return;
    if (netOutput_put(out, answer, sizeof(answer)))
        t->answers++;
}

bool telnet_take(struct telnet *t, const uint8_t byte, struct netOutput *out)
{
    switch (t->state) {
        case TELNET_IAC:
            t->command = byte;
            t->state = TELNET_TEXT;
            if (byte == TELNET_IAC_BYTE)
                return true;
            if (byte == TELNET_SB)
                t->state = TELNET_SUB;
            else if ((byte >= TELNET_WILL) && (byte <= TELNET_DONT))
                t->state = TELNET_OPTION;
            return false;
        case TELNET_OPTION:
            refuse(t, byte, out);
            t->state = TELNET_TEXT;
            return false;
        case TELNET_SUB:
            if (byte == TELNET_IAC_BYTE)
                t->state = TELNET_SUB_IAC;
            return false;
        case TELNET_SUB_IAC:
            t->state = (byte == TELNET_SE) ? TELNET_TEXT : TELNET_SUB;
            return false;
        case TELNET_TEXT:
        default:
            if (byte != TELNET_IAC_BYTE)
                return true;
            t->state = TELNET_IAC;
            return false;
    }
}

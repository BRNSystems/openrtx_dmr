/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_CONSOLE_H
#define NET_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The last lines of a terminal: ASCII lines with '\n', the oldest go when it
 * is full. Escape sequences and control characters do not get in.
 */

#define NET_CONSOLE_SIZE 1200 ///< With the NUL.
#define NET_OUTPUT_SIZE 480

struct netConsole {
    uint16_t len;
    uint8_t state; ///< enum consoleState in net_console.c.
    char text[NET_CONSOLE_SIZE];
};

/**
 * Bytes to be sent: what does not fit is left out, whole.
 */
struct netOutput {
    uint16_t len;
    char buf[NET_OUTPUT_SIZE];
};

/**
 * Add a character from the network.
 *
 * @param c: the console.
 * @param ch: the character, or a byte of one in UTF-8.
 */
void netConsole_put(struct netConsole *c, const char ch);

/**
 * Add a line of our own, on a line of its own.
 *
 * @param c: the console.
 * @param format: as for printf(), without the line end; 160 characters are
 * kept.
 */
void netConsole_line(struct netConsole *c, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/**
 * Add bytes to be sent.
 *
 * @param out: the output.
 * @param data: the bytes.
 * @param len: how many.
 * @return false if they do not fit.
 */
bool netOutput_put(struct netOutput *out, const void *data, const size_t len);

/**
 * Add a line to be sent, with CR LF.
 *
 * @param out: the output.
 * @param format: as for printf().
 * @return false if it does not fit.
 */
bool netOutput_line(struct netOutput *out, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/**
 * Telnet as it is read, RFC 854: commands are taken out, options refused.
 */
struct telnet {
    uint8_t state;   ///< enum telnetState in net_console.c.
    uint8_t command; ///< Being read.
    uint8_t answers; ///< Refusals sent.
};

/**
 * Read a byte.
 *
 * @param t: the state, zeroed for a new connection.
 * @param byte: the byte.
 * @param out: gets the refusals.
 * @return true if the byte is one of the text.
 */
bool telnet_take(struct telnet *t, const uint8_t byte, struct netOutput *out);

#ifdef __cplusplus
}
#endif

#endif // NET_CONSOLE_H

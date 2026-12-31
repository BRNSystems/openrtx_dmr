/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IRC_H
#define IRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/net_console.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Internet Relay Chat, the client's side: RFC 1459 and 2812, with what
 * modern.ircdocs.horse says of today's servers. One channel. It reads and
 * writes texts; the connection is net_term.c's.
 */

#define IRC_NAME_SIZE 32  ///< Nick or channel, with the NUL.
#define IRC_LINE_SIZE 512 ///< RFC 1459, 2.3, with CR LF.
#define IRC_PORT 6667

struct irc {
    uint32_t pongAt; ///< When the last PING was answered.
    uint16_t len;
    uint8_t renamed; ///< Times the nick was in use.
    bool registered; ///< The server has taken us.
    bool ponged;
    char nick[IRC_NAME_SIZE];
    char channel[IRC_NAME_SIZE];
    char line[IRC_LINE_SIZE];
};

/**
 * Introduce ourselves on a new connection.
 *
 * @param irc: the state, set up.
 * @param nick: name to use: what is not allowed in it becomes "_".
 * @param channel: channel to join, "#" may be missing; "" for none.
 * @param out: gets what is to be sent.
 */
void irc_start(struct irc *irc, const char *nick, const char *channel,
               struct netOutput *out);

/**
 * Read a byte from the server.
 *
 * @param irc: the state.
 * @param byte: the byte.
 * @param now: tick, ms.
 * @param con: gets what there is to show.
 * @param out: gets the answer to a PING, one in 20 s.
 */
void irc_take(struct irc *irc, const char byte, const uint32_t now,
              struct netConsole *con, struct netOutput *out);

/**
 * Send what was typed: a text for the channel, or /me, /msg, /nick, /join,
 * /quit.
 *
 * @param irc: the state.
 * @param text: the line.
 * @param con: gets it too.
 * @param out: gets what is to be sent.
 */
void irc_say(struct irc *irc, const char *text, struct netConsole *con,
             struct netOutput *out);

#ifdef __cplusplus
}
#endif

#endif // IRC_H

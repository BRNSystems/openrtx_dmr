/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_TERM_H
#define NET_TERM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The terminal without its screen (docs/specs/net-clients.md, Terminal and
 * IRC): a connection of net_socket.h, its last lines and what is typed. One
 * thread calls all of it. The memory, 2.5 KB, is on the heap while it is
 * open.
 */

/**
 * What is spoken on the connection.
 */
enum netTermKind {
    NET_TERM_TELNET = 0,
    NET_TERM_TCP,   ///< Lines as they are.
    NET_TERM_UDP,   ///< Each line a datagram, without a line end.
    NET_TERM_ROOM,  ///< The radio's own chat room, core/net_talk.h.
    NET_TERM_IRC,
    NET_TERM_KINDS, ///< Number of kinds, not a kind.
};

/**
 * Whom to connect to.
 */
struct netTermTarget {
    /// Name, address or DMR ID, with ":port" or without. Not for NET_TERM_ROOM.
    const char *host;
    const char *nick;    ///< With NET_TERM_IRC only.
    const char *channel; ///< As nick.
    uint8_t kind;        ///< enum netTermKind.
    uint8_t link;        ///< enum netLink.
};

struct netTermView {
    const char *text; ///< The last lines.
    const char *note; ///< State of the connection, for the user.
    bool open;        ///< Lines can be sent.
    bool over;        ///< The connection has ended, or did not come about.
    bool password;    ///< The next line is a password, which is not sent.
    bool limited;     ///< Waits for its share of time on the air.
};

/**
 * Connect. The one open before is closed.
 *
 * @param target: whom to.
 * @return 0, or a negative errno value, for netSocket_problem().
 */
int netTerm_open(const struct netTermTarget *target);

/**
 * Close it. Safe when closed.
 */
void netTerm_close(void);

/**
 * Send what was typed. After a challenge of another radio's command line it
 * is the password: only the answer to the challenge is sent.
 *
 * @param text: the line, printable ASCII.
 * @return false if there is no place yet: what was sent before still waits.
 */
bool netTerm_say(const char *text);

/**
 * Go on. Called every few ms.
 *
 * @param now: tick, ms.
 * @return true if there is something new to show.
 */
bool netTerm_poll(const uint32_t now);

/**
 * @param view: filled; valid up to the next call of another function.
 */
void netTerm_view(struct netTermView *view);

#ifdef __cplusplus
}
#endif

#endif // NET_TERM_H

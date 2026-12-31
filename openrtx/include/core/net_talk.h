/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_TALK_H
#define NET_TALK_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/net_auth.h"
#include "core/net_room.h"
#include "core/tcp.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The servers that talk in lines, docs/specs/net-clients.md: the command
 * line (core/net_shell.h) and the chat room. Each connection has 0.9 KB on
 * the heap while it is open, and the room 2.1 KB, which the web page shows
 * too (docs/specs/web-guests.md). On the host link thread, but for the
 * room's place of the radio's user.
 */

#define NET_TALK_SHELL 23 ///< Port: telnet.
#define NET_TALK_ROOM 87  ///< Port: "any private terminal link" of IANA.
#define NET_TALK_LINE 161 ///< Longest line, with the NUL.

struct netTalk;

/**
 * The connections of a server, by their index.
 */
struct netTalks {
    struct netTalk *talk[TCP_CONNS];
    struct netTalks *other;    ///< Of the other network, or NULL: one room.
    struct netAuthLimit limit; ///< Wrong passwords.
    bool air;                  ///< By radio.
};

/**
 * @param port: NET_TALK_SHELL or NET_TALK_ROOM.
 * @return true if the settings turn it on.
 */
bool netTalk_isOn(const uint16_t port);

/**
 * Let a connection go on by a step.
 *
 * @param t: the connections.
 * @param index: which one.
 * @param c: the connection, open, with the port of one of the two.
 * @param mutex: lock of the connection.
 * @param now: tick, ms.
 * @return true if there is more to do at once.
 */
bool netTalk_run(struct netTalks *t, const size_t index, struct tcpConn *c,
                 pthread_mutex_t *mutex, const uint32_t now);

/**
 * Forget a connection that is no more, if there was one.
 *
 * @param t: the connections.
 * @param index: which one.
 */
void netTalk_drop(struct netTalks *t, const size_t index);

/**
 * Between the radio's user and the room, and the memory of the room: to be
 * called once in each round.
 *
 * @param t: the connections.
 * @param now: tick, ms.
 */
void netTalk_runRoom(struct netTalks *t, const uint32_t now);

/**
 * The networks changed: link their connections to one room. Without any the
 * room is forgotten.
 *
 * @param cable: the connections at the cable, or NULL.
 * @param air: those by radio, or NULL.
 */
void netTalk_setNetworks(struct netTalks *cable, struct netTalks *air);

/*
 * The room for the web page
 */

/**
 * @param room: set to what the room remembers.
 * @return false if there is no room.
 */
bool netTalk_getRoom(const struct netRoom **room);

/**
 * Somebody on the web page asks for lines.
 *
 * @param name: how he calls himself.
 * @param now: tick, ms.
 * @return true if he can have the name: it is one, and nobody of port 87 has
 * it.
 */
bool netTalk_visit(const char *name, const uint32_t now);

/**
 * Somebody on the web page writes a line.
 *
 * @param name: his name.
 * @param text: the line, changed in place: http_clean().
 * @param guest: without the password: he has to wait after some lines.
 * @param now: tick, ms.
 * @return 0, -EINVAL without a text or with a wrong name, -EAGAIN too soon,
 * -ENOENT without a room.
 */
int netTalk_write(const char *name, char *text, const bool guest,
                  const uint32_t now);

/**
 * Who is there: "2 anna bob".
 *
 * @param out: gets the number and as many names as fit.
 * @param size: its size.
 * @param now: tick, ms.
 */
void netTalk_who(char *out, const size_t size, const uint32_t now);

/*
 * The radio's user in the room, from the user interface's thread
 */

/**
 * Take part.
 *
 * @return 0, -ENOMEM, or -EACCES if the room is off.
 */
int netTalk_join(void);

/**
 * Leave. Safe when not there.
 */
void netTalk_leave(void);

/**
 * Say something.
 *
 * @param text: the line, printable ASCII.
 * @return false if the line before was not taken yet.
 */
bool netTalk_say(const char *text);

/**
 * Take what the others said.
 *
 * @param buf: where to.
 * @param size: its size.
 * @return bytes written.
 */
size_t netTalk_read(char *buf, const size_t size);

/**
 * @param now: tick, ms.
 * @return true if the room is on a network.
 */
bool netTalk_isServed(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_TALK_H

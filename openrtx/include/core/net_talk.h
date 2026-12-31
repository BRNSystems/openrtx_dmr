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
#include "core/tcp.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The servers that talk in lines, docs/specs/net-clients.md: the command
 * line (core/net_shell.h) and the chat room. Each connection has 0.9 KB on
 * the heap while it is open. On the host link thread, but for the room's
 * place of the radio's user.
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
 * Between the radio's user and the room: to be called once in each round.
 *
 * @param t: the connections.
 * @param now: tick, ms.
 */
void netTalk_runRoom(struct netTalks *t, const uint32_t now);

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

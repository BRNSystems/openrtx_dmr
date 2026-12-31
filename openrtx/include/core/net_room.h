/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_ROOM_H
#define NET_ROOM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/net_bucket.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the chat room remembers, docs/specs/web-guests.md: the last lines,
 * each with a number, and the names of those who asked for them from the web
 * page. Nothing else is kept of a visitor. It knows no network. Of one
 * thread.
 */

#define NET_ROOM_NAME 17        ///< Of a name, with its NUL.
#define NET_ROOM_LINE 181       ///< Longest line with name and NUL.
#define NET_ROOM_TEXT 1536      ///< Bytes of the lines kept.
#define NET_ROOM_VISITORS 16    ///< Names listed.
#define NET_ROOM_CROWD 32       ///< Bytes of the table of all others.
#define NET_ROOM_AWAY_MS 180000 ///< A name counts so long after it asked.

/**
 * Someone on the web page.
 */
struct netVisitor {
    uint32_t seen;            ///< Tick, ms.
    char name[NET_ROOM_NAME]; ///< Empty: a free place.
};

/**
 * The room.
 */
struct netRoom {
    uint32_t newest;         ///< Number of the last line, 0 before any.
    uint32_t turned;         ///< When crowd was turned over.
    struct netBucket guests; ///< Lines written without the password.
    uint16_t len;            ///< Bytes of text in use.
    uint16_t count;          ///< Lines in it.
    struct netVisitor visitors[NET_ROOM_VISITORS];
    /// A bit for the hash of a name with no place in the list: seen since
    /// crowd was turned over, and in the time before.
    uint8_t crowd[2][NET_ROOM_CROWD];
    char text[NET_ROOM_TEXT]; ///< The lines, a NUL after each.
};

/**
 * Empty a room.
 *
 * @param room: the room.
 * @param now: tick, ms.
 */
void netRoom_init(struct netRoom *room, const uint32_t now);

/**
 * Add a line. The oldest ones go.
 *
 * @param room: the room.
 * @param line: the line, cut to NET_ROOM_LINE.
 */
void netRoom_add(struct netRoom *room, const char *line);

/**
 * @param room: the room.
 * @param number: number of a line.
 * @return the line, NULL if it is not there any more or not yet.
 */
const char *netRoom_line(const struct netRoom *room, const uint32_t number);

/**
 * @param name: a name.
 * @return true if it may be one: letters, digits, '-', '_' and '/'.
 */
bool netRoom_isName(const char *name);

/**
 * Somebody on the web page asked for lines.
 *
 * @param room: the room.
 * @param name: the name, a valid one.
 * @param now: tick, ms.
 */
void netRoom_seen(struct netRoom *room, const char *name, const uint32_t now);

/**
 * @param room: the room.
 * @param index: a place of the list, below NET_ROOM_VISITORS.
 * @param now: tick, ms.
 * @return the name of who is there, NULL if nobody is.
 */
const char *netRoom_visitor(const struct netRoom *room, const size_t index,
                            const uint32_t now);

/**
 * @param room: the room.
 * @param name: a name, any case.
 * @param now: tick, ms.
 * @return true if somebody of the list has it.
 */
bool netRoom_has(const struct netRoom *room, const char *name,
                 const uint32_t now);

/**
 * How many more are there than those of the list. Some too few, if they are
 * many.
 *
 * @param room: the room.
 * @param now: tick, ms.
 * @return how many.
 */
size_t netRoom_others(struct netRoom *room, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_ROOM_H

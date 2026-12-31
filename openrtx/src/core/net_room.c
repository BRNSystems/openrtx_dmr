/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_room.h"

#include <string.h>
#include <strings.h>

#define HASH_START 5381U ///< Of the hash of D. J. Bernstein, times 33.
#define HASH_FACTOR 33U
#define CASE_BIT 0x20    ///< Between a letter and its capital.

void netRoom_init(struct netRoom *room, const uint32_t now)
{
    memset(room, 0x00, sizeof(*room));
    room->turned = now;
}

void netRoom_add(struct netRoom *room, const char *line)
{
    const size_t whole = strlen(line);
    const size_t len = (whole < NET_ROOM_LINE) ? whole : (NET_ROOM_LINE - 1);

    while ((room->len + len + 1) > NET_ROOM_TEXT) {
        const size_t first = strlen(room->text) + 1;
        room->len -= first;
        room->count--;
        memmove(room->text, room->text + first, room->len);
    }

    memcpy(room->text + room->len, line, len);
    room->text[room->len + len] = '\0';
    room->len += len + 1;
    room->count++;
    room->newest++;
}

const char *netRoom_line(const struct netRoom *room, const uint32_t number)
{
    const char *line = room->text;

    if ((number > room->newest) || ((room->newest - number) >= room->count))
        return NULL;

    for (uint32_t i = room->newest - room->count + 1; i < number; i++)
        line += strlen(line) + 1;

    return line;
}

bool netRoom_isName(const char *name)
{
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz"
                                "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                "0123456789-_/";
    const size_t len = strspn(name, chars);

    return (len > 0) && (len < NET_ROOM_NAME) && (name[len] == '\0');
}

/*
 * Forget those of the crowd that were not seen for long.
 */
static void turnCrowd(struct netRoom *room, const uint32_t now)
{
    const uint32_t past = now - room->turned;

    if (past < NET_ROOM_AWAY_MS)
        return;

    if (past < (2 * NET_ROOM_AWAY_MS))
        memcpy(room->crowd[1], room->crowd[0], NET_ROOM_CROWD);
    else
        memset(room->crowd[1], 0x00, NET_ROOM_CROWD);
    memset(room->crowd[0], 0x00, NET_ROOM_CROWD);
    room->turned = now;
}

void netRoom_seen(struct netRoom *room, const char *name, const uint32_t now)
{
    struct netVisitor *place = NULL;
    uint32_t hash = HASH_START;

    for (size_t i = 0; i < NET_ROOM_VISITORS; i++) {
        struct netVisitor *visitor = &room->visitors[i];
        if (strcasecmp(visitor->name, name) == 0) {
            visitor->seen = now;
            return;
        }
        if ((place == NULL) && (netRoom_visitor(room, i, now) == NULL))
            place = visitor;
    }

    for (const char *p = name; *p != '\0'; p++)
        hash = (hash * HASH_FACTOR) ^ (uint8_t)(*p | CASE_BIT);
    const size_t at = (hash ^ (hash >> 16)) % (8 * NET_ROOM_CROWD);
    const uint8_t bit = 1U << (at % 8);

    turnCrowd(room, now);
    if (place == NULL) {
        room->crowd[0][at / 8] |= bit;
        return;
    }

    // In the list it is not counted twice
    room->crowd[0][at / 8] &= ~bit;
    room->crowd[1][at / 8] &= ~bit;
    strcpy(place->name, name);
    place->seen = now;
}

const char *netRoom_visitor(const struct netRoom *room, const size_t index,
                            const uint32_t now)
{
    const struct netVisitor *visitor = &room->visitors[index];

    if ((visitor->name[0] == '\0')
        || ((now - visitor->seen) >= NET_ROOM_AWAY_MS))
        return NULL;

    return visitor->name;
}

bool netRoom_has(const struct netRoom *room, const char *name,
                 const uint32_t now)
{
    for (size_t i = 0; i < NET_ROOM_VISITORS; i++) {
        const char *visitor = netRoom_visitor(room, i, now);
        if ((visitor != NULL) && (strcasecmp(visitor, name) == 0))
            return true;
    }

    return false;
}

size_t netRoom_others(struct netRoom *room, const uint32_t now)
{
    size_t count = 0;

    turnCrowd(room, now);
    for (size_t i = 0; i < NET_ROOM_CROWD; i++) {
        for (uint8_t bits = room->crowd[0][i] | room->crowd[1][i]; bits != 0;
             bits &= bits - 1)
            count++;
    }

    return count;
}

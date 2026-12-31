/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_talk.h"
#include "core/memory_profiling.h"
#include "core/net_console.h"
#include "core/net_shell.h"
#include "core/state.h"
#include "core/utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NAME_SIZE 17
#define LOGIN_MS 60000  ///< From the connection to the password or name.
#define LOGIN_AIR_MS 300000
#define SHELL_MS 600000 ///< Of silence, then it ends.
#define ROOM_MS 3600000
#define SERVED_MS 1000
#define HEAP_MIN 8192        ///< Left free for the radio.
#define SEATS (2 * TCP_CONNS) ///< Of the room.
#define RADIO_SEAT SEATS
#define RADIO_NAME "(radio)" ///< Nobody else can have it: see isName().

/**
 * A connection.
 */
struct netTalk {
    struct netOutput out;
    struct telnet telnet;
    uint16_t port;
    uint8_t lineLen;
    bool ending;          ///< Close it when all is sent.
    bool hasLine;         ///< To be taken.
    char line[NET_TALK_LINE];
    char name[NAME_SIZE]; ///< In the room, "" before it is given.
    uint8_t inbox[TCP_INBOX];
    struct netShellSession shell;
};

/**
 * The place of the radio's user.
 */
struct radioSeat {
    struct netOutput heard;
    uint32_t served; ///< When the room was last run.
    bool wasServed;
    bool greeted;    ///< The others know.
    char said[NET_TALK_LINE];
};

static pthread_mutex_t seatMutex = PTHREAD_MUTEX_INITIALIZER;
static struct radioSeat *seat; ///< Under seatMutex.

bool netTalk_isOn(const uint16_t port)
{
    switch (port) {
        case NET_TALK_SHELL:
            return netShell_isOn();
        case NET_TALK_ROOM:
            return state.settings.netChat != 0;
        default:
            return false;
    }
}

/*
 * The room
 */

/*
 * A connection of the room, which is one for both networks: those of the
 * other one follow.
 */
static struct netTalk *seatOf(const struct netTalks *t, const size_t index)
{
    if (index < TCP_CONNS)
        return t->talk[index];

    return (t->other != NULL) ? t->other->talk[index - TCP_CONNS] : NULL;
}

/*
 * A line for all but one. Who does not read loses it.
 *
 * @param from: index of the one, or RADIO_SEAT for the radio's user.
 */
static void tellOthers(struct netTalks *t, const size_t from,
                       const char *format, const char *name, const char *text)
{
    for (size_t i = 0; i < SEATS; i++) {
        struct netTalk *talk = seatOf(t, i);
        if ((i != from) && (talk != NULL) && (talk->name[0] != '\0'))
            netOutput_line(&talk->out, format, name, text);
    }

    pthread_mutex_lock(&seatMutex);
    if ((seat != NULL) && (from != RADIO_SEAT))
        netOutput_line(&seat->heard, format, name, text);
    pthread_mutex_unlock(&seatMutex);
}

static bool isName(const char *name)
{
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz"
                                "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                "0123456789-_/";
    const size_t len = strspn(name, chars);

    return (len > 0) && (len < NAME_SIZE) && (name[len] == '\0');
}

static bool isTaken(const struct netTalks *t, const char *name)
{
    for (size_t i = 0; i < SEATS; i++) {
        const struct netTalk *talk = seatOf(t, i);
        if ((talk != NULL) && (strcasecmp(talk->name, name) == 0))
            return true;
    }

    return false;
}

static void putNames(const struct netTalks *t, struct netOutput *out)
{
    char names[SEATS * NAME_SIZE] = "";
    size_t len = 0;

    for (size_t i = 0; i < SEATS; i++) {
        const struct netTalk *talk = seatOf(t, i);
        if ((talk != NULL) && (talk->name[0] != '\0'))
            len += sniprintf(names + len, sizeof(names) - len, " %s",
                             talk->name);
    }
    // Read without the lock: only whether there is one
    netOutput_line(out, "* Here:%s%s", names,
                   (seat != NULL) ? " " RADIO_NAME : "");
}

static void roomLine(struct netTalks *t, const size_t index)
{
    struct netTalk *talk = t->talk[index];
    const char *line = talk->line;

    if (talk->name[0] != '\0') {
        if (strcmp(line, "/quit") == 0)
            talk->ending = true;
        else if (strcmp(line, "/who") == 0)
            putNames(t, &talk->out);
        else if (line[0] != '\0')
            tellOthers(t, index, "<%s> %s", talk->name, line);
        return;
    }

    if (!isName(line) || isTaken(t, line)) {
        netOutput_line(&talk->out, "Letters and digits, up to %d, not in use.",
                       NAME_SIZE - 1);
        netOutput_put(&talk->out, "Name: ", 6);
        return;
    }
    strcpy(talk->name, line);
    putNames(t, &talk->out);
    tellOthers(t, index, "* %s joined%s", talk->name, "");
}

static void leave(struct netTalks *t, const size_t index)
{
    char *name = t->talk[index]->name;

    if (name[0] != '\0')
        tellOthers(t, index, "* %s left%s", name, "");
    name[0] = '\0';
}

/*
 * Connections
 */

static bool shellBusy(const struct netTalks *t)
{
    for (size_t i = 0; i < TCP_CONNS; i++) {
        const struct netTalk *talk = t->talk[i];
        if ((talk != NULL) && (talk->port == NET_TALK_SHELL) && !talk->ending)
            return true;
    }

    return false;
}

static struct netTalk *begin(struct netTalks *t, const uint16_t port)
{
    if ((getHeapSize() != 0) && (getCurrentFreeHeap() < HEAP_MIN))
        return NULL;

    struct netTalk *talk = (struct netTalk *)calloc(1, sizeof(*talk));
    if (talk == NULL)
        return NULL;

    talk->port = port;
    if (port == NET_TALK_ROOM) {
        netOutput_line(&talk->out, "OpenRTX chat. Everybody on the way can "
                                   "read it. /who /quit");
        netOutput_put(&talk->out, "Name: ", 6);
    } else if (shellBusy(t)) {
        netOutput_line(&talk->out, "In use");
        talk->ending = true;
    } else {
        netShell_start(&talk->shell, t->air, &talk->out);
    }

    return talk;
}

void netTalk_drop(struct netTalks *t, const size_t index)
{
    struct netTalk *talk = t->talk[index];

    if (talk == NULL)
        return;

    leave(t, index);
    t->talk[index] = NULL;
    free(talk);
}

/*
 * Read up to the end of a line, under the lock. What is longer is cut.
 */
static void readLine(struct netTalk *talk, struct tcpConn *c)
{
    const size_t len = tcp_received(c);
    size_t used = 0;

    while ((used < len) && !talk->hasLine) {
        const uint8_t byte = c->in[used++];
        if (telnet_take(&talk->telnet, byte, &talk->out) == false)
            continue;
        if (byte == '\n')
            talk->hasLine = true;
        else if (((byte == '\b') || (byte == 0x7F)) && (talk->lineLen > 0))
            talk->lineLen--;
        else if ((byte >= ' ') && (byte <= '~')
                 && (talk->lineLen < (NET_TALK_LINE - 1)))
            talk->line[talk->lineLen++] = byte;
    }
    tcp_consume(c, used);
}

static void send(struct netTalk *talk, struct tcpConn *c)
{
    struct netOutput *out = &talk->out;
    const size_t len = (out->len < TCP_BLOCK) ? out->len : TCP_BLOCK;
    const bool last = talk->ending && (len == out->len);

    if (((len == 0) && !last) || !tcp_canSend(c))
        return;

    memcpy(c->buf, out->buf, len);
    out->len -= len;
    memmove(out->buf, out->buf + len, out->len);
    tcp_send(c, len, last);
}

static uint32_t silence(const struct netTalks *t, const struct netTalk *talk)
{
    if (talk->shell.open)
        return SHELL_MS;
    if (talk->name[0] != '\0')
        return ROOM_MS;

    return t->air ? LOGIN_AIR_MS : LOGIN_MS;
}

static void takeLine(struct netTalks *t, const size_t index, const uint32_t now)
{
    struct netTalk *talk = t->talk[index];

    talk->line[talk->lineLen] = '\0';
    if (talk->port == NET_TALK_ROOM)
        roomLine(t, index);
    else if (netShell_line(&talk->shell, &t->limit, talk->line, now, &talk->out)
             == false)
        talk->ending = true;
    talk->lineLen = 0;
    talk->hasLine = false;
}

bool netTalk_run(struct netTalks *t, const size_t index, struct tcpConn *c,
                 pthread_mutex_t *mutex, const uint32_t now)
{
    pthread_mutex_lock(mutex);
    const uint16_t port = c->port;
    const bool ready = (c->state != TCP_FREE) && (c->state != TCP_SYN_RECEIVED);
    const bool fresh = ready && c->fresh;
    pthread_mutex_unlock(mutex);

    if (fresh) {
        // The place of another one, which ended since the last call
        netTalk_drop(t, index);
        t->talk[index] = begin(t, port);
    }

    struct netTalk *talk = t->talk[index];
    if (!ready)
        return false;

    if ((talk != NULL)
        && ((netTalk_isOn(port) == false)
            || ((port == NET_TALK_SHELL) && !netShell_valid(&talk->shell))))
        talk->ending = true;

    pthread_mutex_lock(mutex);
    if ((c->fresh != fresh) || (c->port != port) || (talk == NULL)) {
        // Another one again: the next call sees to it. Without memory it ends
        if (talk == NULL)
            tcp_reset(c);
        pthread_mutex_unlock(mutex);
        return false;
    }
    if (fresh) {
        c->fresh = false;
        tcp_setInbox(c, talk->inbox, sizeof(talk->inbox));
    }
    c->silence = silence(t, talk);
    // Nothing is taken while there may be no room for its answer
    if (!talk->ending && (talk->out.len == 0))
        readLine(talk, c);
    if (c->peerDone && (tcp_received(c) == 0) && !talk->hasLine)
        talk->ending = true;
    pthread_mutex_unlock(mutex);

    const bool took = talk->hasLine;
    if (took)
        takeLine(t, index, now);
    if (talk->ending)
        leave(t, index);

    pthread_mutex_lock(mutex);
    if (!c->fresh && (c->in == talk->inbox))
        send(talk, c);
    pthread_mutex_unlock(mutex);
    return took;
}

/*
 * The radio's user
 */

void netTalk_runRoom(struct netTalks *t, const uint32_t now)
{
    char said[NET_TALK_LINE] = "";
    bool joined = false;

    pthread_mutex_lock(&seatMutex);
    if ((seat != NULL) && netTalk_isOn(NET_TALK_ROOM)) {
        seat->served = now;
        seat->wasServed = true;
        joined = !seat->greeted;
        seat->greeted = true;
        if (joined)
            putNames(t, &seat->heard);
        strcpy(said, seat->said);
        seat->said[0] = '\0';
    }
    pthread_mutex_unlock(&seatMutex);

    if (joined)
        tellOthers(t, RADIO_SEAT, "* %s joined%s", RADIO_NAME, "");
    if (said[0] != '\0')
        tellOthers(t, RADIO_SEAT, "<%s> %s", RADIO_NAME, said);
}

int netTalk_join(void)
{
    if (netTalk_isOn(NET_TALK_ROOM) == false)
        return -EACCES;

    struct radioSeat *fresh = (struct radioSeat *)calloc(1, sizeof(*fresh));
    if (fresh == NULL)
        return -ENOMEM;

    netTalk_leave();
    pthread_mutex_lock(&seatMutex);
    seat = fresh;
    pthread_mutex_unlock(&seatMutex);
    return 0;
}

void netTalk_leave(void)
{
    pthread_mutex_lock(&seatMutex);
    struct radioSeat *old = seat;
    seat = NULL;
    pthread_mutex_unlock(&seatMutex);
    free(old);
}

bool netTalk_say(const char *text)
{
    bool taken = false;

    pthread_mutex_lock(&seatMutex);
    if ((seat != NULL) && (seat->said[0] == '\0')) {
        strncpy(seat->said, text, NET_TALK_LINE - 1);
        taken = true;
    }
    pthread_mutex_unlock(&seatMutex);

    return taken;
}

size_t netTalk_read(char *buf, const size_t size)
{
    size_t len = 0;

    pthread_mutex_lock(&seatMutex);
    if (seat != NULL) {
        struct netOutput *heard = &seat->heard;
        len = (heard->len < size) ? heard->len : size;
        memcpy(buf, heard->buf, len);
        heard->len -= len;
        memmove(heard->buf, heard->buf + len, heard->len);
    }
    pthread_mutex_unlock(&seatMutex);

    return len;
}

bool netTalk_isServed(const uint32_t now)
{
    pthread_mutex_lock(&seatMutex);
    const bool served = (seat != NULL) && seat->wasServed
                     && ((now - seat->served) < SERVED_MS);
    pthread_mutex_unlock(&seatMutex);

    return served;
}

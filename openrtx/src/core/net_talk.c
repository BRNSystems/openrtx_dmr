/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_talk.h"
#include "core/html_text.h"
#include "core/http.h"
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

#define NAME_SIZE NET_ROOM_NAME
#define LOGIN_MS 60000  ///< From the connection to the password or name.
#define LOGIN_AIR_MS 300000
#define SHELL_MS 600000 ///< Of silence, then it ends.
#define ROOM_MS 3600000
#define SERVED_MS 1000
#define HEAP_MIN 8192        ///< Left free for the radio.
#define SEATS (2 * TCP_CONNS) ///< Of the room.
#define RADIO_SEAT SEATS
#define WEB (SEATS + 1) ///< Not one of the room: of the web page.
#define RADIO_NAME "(radio)" ///< Nobody else can have it: netRoom_isName().
#define WHO_SIZE 161         ///< Of the names listed.
#define HISTORY 3            ///< Lines somebody new gets.
#define GUEST_LINES 8        ///< Written at once by all guests together,
#define GUEST_MS 2000        ///< then one in this time.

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

// Host link thread only
static struct netTalks *talks; ///< Of any network, NULL without one.
static struct netRoom *room;   ///< While there is a network.

/*
 * Whether there is a room, for port 87 or for the web page.
 */
static bool hasRoom(void)
{
    const settings_t *s = &state.settings;

    return (s->netChat != 0)
        || ((s->netServices != NET_SERVICES_OFF)
            && settings_netPage(s, NET_PAGE_CHAT));
}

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
 * A line for the radio's user, whose font has no accents.
 */
static void putPlain(struct netOutput *out, const char *line)
{
    char plain[NET_ROOM_LINE];
    size_t len = 0;

    for (const uint8_t *p = (const uint8_t *)line; *p != '\0'; p++) {
        // Two bytes, as clean texts have them: U+0080 to U+07FF
        const bool isPair = ((p[0] & 0xE0) == 0xC0) && ((p[1] & 0xC0) == 0x80);
        const char letter = isPair ? htmlText_fold(((p[0] & 0x1FU) << 6)
                                                   | (p[1] & 0x3FU)) :
                                     '\0';
        if (letter != '\0') {
            plain[len++] = letter;
            p++;
        } else {
            plain[len++] = *p;
        }
    }
    plain[len] = '\0';
    netOutput_line(out, "%s", plain);
}

/*
 * A line for all but one. Who does not read loses it.
 *
 * @param from: index of the one, RADIO_SEAT for the radio's user, or WEB.
 */
static void tellOthers(struct netTalks *t, const size_t from,
                       const char *format, const char *name, const char *text)
{
    char line[NET_ROOM_LINE];

    sniprintf(line, sizeof(line), format, name, text);
    // Those of port 87 write what they like
    http_clean(line, sizeof(line) - 1);
    if (room != NULL)
        netRoom_add(room, line);

    for (size_t i = 0; i < SEATS; i++) {
        struct netTalk *talk = seatOf(t, i);
        if ((i != from) && (talk != NULL) && (talk->name[0] != '\0'))
            netOutput_line(&talk->out, "%s", line);
    }

    pthread_mutex_lock(&seatMutex);
    if ((seat != NULL) && (from != RADIO_SEAT))
        putPlain(&seat->heard, line);
    pthread_mutex_unlock(&seatMutex);
}

/*
 * Whether somebody of port 87 has a name.
 */
static bool isSeated(const struct netTalks *t, const char *name)
{
    for (size_t i = 0; i < SEATS; i++) {
        const struct netTalk *talk = seatOf(t, i);
        if ((talk != NULL) && (strcasecmp(talk->name, name) == 0))
            return true;
    }

    return false;
}

/*
 * Add a name to a list, if it fits as a whole.
 */
static void addName(char *list, const size_t size, const char *name)
{
    const size_t len = strlen(list);

    if ((len + 1 + strlen(name)) < size)
        sniprintf(list + len, size - len, " %s", name);
}

/*
 * The names of who is there, each with a space before.
 *
 * @return how many are there, also those that did not fit.
 */
static size_t listNames(const struct netTalks *t, char *list, const size_t size,
                        const uint32_t now)
{
    size_t count = 0;

    list[0] = '\0';
    for (size_t i = 0; i < SEATS; i++) {
        const struct netTalk *talk = seatOf(t, i);
        if ((talk != NULL) && (talk->name[0] != '\0')) {
            addName(list, size, talk->name);
            count++;
        }
    }
    for (size_t i = 0; (room != NULL) && (i < NET_ROOM_VISITORS); i++) {
        const char *name = netRoom_visitor(room, i, now);
        if (name != NULL) {
            addName(list, size, name);
            count++;
        }
    }
    // Read without the lock: only whether there is one
    if (seat != NULL) {
        addName(list, size, RADIO_NAME);
        count++;
    }

    return count + ((room != NULL) ? netRoom_others(room, now) : 0);
}

/*
 * For somebody new: who is there, and what was said last.
 *
 * @param isRadio: it is the radio's user.
 */
static void welcome(const struct netTalks *t, struct netOutput *out,
                    const bool isRadio, const uint32_t now)
{
    char names[WHO_SIZE];
    uint32_t said[HISTORY];
    size_t count = 0;

    listNames(t, names, sizeof(names), now);
    netOutput_line(out, "* Here:%s", names);
    if (room == NULL)
        return;

    const char *line;
    for (uint32_t n = room->newest;
         (count < HISTORY) && ((line = netRoom_line(room, n)) != NULL); n--) {
        if (line[0] == '<')
            said[count++] = n;
    }
    while (count > 0) {
        line = netRoom_line(room, said[--count]);
        if (isRadio)
            putPlain(out, line);
        else
            netOutput_line(out, "%s", line);
    }
}

static void roomLine(struct netTalks *t, const size_t index, const uint32_t now)
{
    char names[WHO_SIZE];
    struct netTalk *talk = t->talk[index];
    const char *line = talk->line;

    if (talk->name[0] != '\0') {
        if (strcmp(line, "/quit") == 0) {
            talk->ending = true;
        } else if (strcmp(line, "/who") == 0) {
            listNames(t, names, sizeof(names), now);
            netOutput_line(&talk->out, "* Here:%s", names);
        } else if (line[0] != '\0') {
            tellOthers(t, index, "<%s> %s", talk->name, line);
        }
        return;
    }

    if (!netRoom_isName(line) || isSeated(t, line)
        || ((room != NULL) && netRoom_has(room, line, now))) {
        netOutput_line(&talk->out, "Letters and digits, up to %d, not in use.",
                       NAME_SIZE - 1);
        netOutput_put(&talk->out, "Name: ", 6);
        return;
    }
    strcpy(talk->name, line);
    welcome(t, &talk->out, false, now);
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
        roomLine(t, index, now);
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

/*
 * Get or free what the room remembers.
 */
static void keepRoom(const uint32_t now)
{
    if ((room != NULL) && !hasRoom()) {
        free(room);
        room = NULL;
    }
    if ((room != NULL) || !hasRoom()
        || ((getHeapSize() != 0) && (getCurrentFreeHeap() < HEAP_MIN)))
        return;

    room = (struct netRoom *)malloc(sizeof(*room));
    if (room != NULL)
        netRoom_init(room, now);
}

void netTalk_setNetworks(struct netTalks *cable, struct netTalks *air)
{
    if (cable != NULL)
        cable->other = air;
    if (air != NULL)
        air->other = cable;

    talks = (cable != NULL) ? cable : air;
    if (talks == NULL) {
        free(room);
        room = NULL;
    }
}

bool netTalk_getRoom(const struct netRoom **there)
{
    *there = room;
    return room != NULL;
}

bool netTalk_visit(const char *name, const uint32_t now)
{
    if ((room == NULL) || !netRoom_isName(name) || isSeated(talks, name))
        return false;

    netRoom_seen(room, name, now);
    return true;
}

int netTalk_write(const char *name, char *text, const bool guest,
                  const uint32_t now)
{
    if (room == NULL)
        return -ENOENT;
    if (!netRoom_isName(name) || isSeated(talks, name)
        || (http_clean(text, NET_TALK_LINE - 1) == 0))
        return -EINVAL;
    if (guest && !netBucket_take(&room->guests, GUEST_LINES, GUEST_MS, now))
        return -EAGAIN;

    netRoom_seen(room, name, now);
    tellOthers(talks, WEB, "<%s> %s", name, text);
    return 0;
}

void netTalk_who(char *out, const size_t size, const uint32_t now)
{
    char names[WHO_SIZE] = "";
    const size_t count = (talks != NULL) ?
                             listNames(talks, names, sizeof(names), now) :
                             0;

    sniprintf(out, size, "%u%s", (unsigned int)count, names);
}

void netTalk_runRoom(struct netTalks *t, const uint32_t now)
{
    char said[NET_TALK_LINE] = "";
    bool joined = false;

    keepRoom(now);
    pthread_mutex_lock(&seatMutex);
    if ((seat != NULL) && hasRoom()) {
        seat->served = now;
        seat->wasServed = true;
        joined = !seat->greeted;
        seat->greeted = true;
        if (joined)
            welcome(t, &seat->heard, true, now);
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
    if (hasRoom() == false)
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

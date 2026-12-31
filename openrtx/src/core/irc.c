/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/irc.h"
#include "core/utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define PARAMS_MAX 8  ///< Those after it are not looked at.
#define PONG_MS 20000 ///< A PONG may be a transmission.
#define RENAMES_MAX 3
#define CTCP '\x01'
#define COLOUR '\x03'
#define DECIMAL 10

// Replies, RFC 2812, 5
enum ircReply {
    RPL_WELCOME = 1,
    RPL_TOPIC = 332,
    RPL_NAMREPLY = 353,
    ERR_FIRST = 400,
    ERR_NICKNAMEINUSE = 433,
    ERR_LAST = 599,
};

/**
 * A line of the server, taken apart.
 */
struct ircMessage {
    char *from; ///< Nick or server, "" without one.
    char *command;
    char *params[PARAMS_MAX];
    size_t count;
};

static bool isNickChar(const char ch)
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || ((ch >= '0') && (ch <= '9'))
        || ((ch != '\0') && (strchr("-_[]{}\\|^`", ch) != NULL));
}

/*
 * A name without what would end the parameter.
 */
static void setName(char *out, const char *name, const bool isNick)
{
    size_t len = 0;

    if (!isNick && (name[0] != '#') && (name[0] != '&') && (name[0] != '\0'))
        out[len++] = '#';
    for (; (*name != '\0') && (len < (IRC_NAME_SIZE - 1)); name++) {
        const bool good = isNick ? isNickChar(*name) :
                                   ((*name > ' ') && (*name != ','));
        out[len++] = good ? *name : '_';
    }
    out[len] = '\0';
}

void irc_start(struct irc *irc, const char *nick, const char *channel,
               struct netOutput *out)
{
    memset(irc, 0x00, sizeof(*irc));
    setName(irc->nick, (nick[0] != '\0') ? nick : "OpenRTX", true);
    setName(irc->channel, channel, false);
    netOutput_line(out, "NICK %s", irc->nick);
    netOutput_line(out, "USER %s 0 * :OpenRTX", irc->nick);
}

/*
 * Take a line apart, in place: RFC 2812, 2.3.1.
 */
static bool parse(char *line, struct ircMessage *m)
{
    static char none[] = "";
    char *p = line;

    memset(m, 0x00, sizeof(*m));
    m->from = none;
    // Tags of IRCv3, not asked for
    if (*p == '@') {
        p += strcspn(p, " ");
        p += strspn(p, " ");
    }
    if (*p == ':') {
        m->from = ++p;
        p += strcspn(p, " ");
        if (*p != '\0')
            *p++ = '\0';
        m->from[strcspn(m->from, "!@")] = '\0';
    }

    p += strspn(p, " ");
    m->command = p;
    while (*p != '\0') {
        p += strcspn(p, " ");
        while (*p == ' ')
            *p++ = '\0';
        if ((*p == '\0') || (m->count == PARAMS_MAX))
            break;
        if (*p == ':') {
            m->params[m->count++] = p + 1;
            break;
        }
        m->params[m->count++] = p;
    }

    // A command with too few parameters reads empty ones
    for (size_t i = m->count; i < PARAMS_MAX; i++)
        m->params[i] = none;
    return m->command[0] != '\0';
}

/*
 * Take the colours out of a text: the code is followed by numbers.
 */
static void dropColours(char *text)
{
    char *out = text;

    while (*text != '\0') {
        if (*text != COLOUR) {
            *out++ = *text++;
            continue;
        }
        text++;
        for (uint8_t part = 0; part < 2; part++) {
            for (uint8_t i = 0; (i < 2) && (*text >= '0') && (*text <= '9');
                 i++)
                text++;
            if ((part > 0) || (*text != ',') || (text[1] < '0')
                || (text[1] > '9'))
                break;
            text++;
        }
    }
    *out = '\0';
}

static void showText(const struct irc *irc, const struct ircMessage *m,
                     struct netConsole *con)
{
    static const char action[] = "\x01"
                                 "ACTION ";
    char *text = m->params[1];
    const bool toUs = (strcasecmp(m->params[0], irc->nick) == 0);

    dropColours(text);
    if (strcasecmp(m->command, "NOTICE") == 0) {
        if (text[0] != CTCP)
            netConsole_line(con, "-%.31s- %s", m->from, text);
    } else if (strncmp(text, action, sizeof(action) - 1) == 0) {
        netConsole_line(con, "* %.31s %s", m->from, text + sizeof(action) - 1);
    } else if (text[0] != CTCP) {
        // Other requests of clients to clients get no answer
        netConsole_line(con, toUs ? "*%.31s* %s" : "<%.31s> %s", m->from, text);
    }
}

static void showEvent(struct irc *irc, const struct ircMessage *m,
                      struct netConsole *con)
{
    if (strcasecmp(m->command, "JOIN") == 0) {
        netConsole_line(con, "* %.31s joined %.31s", m->from, m->params[0]);
    } else if ((strcasecmp(m->command, "PART") == 0)
               || (strcasecmp(m->command, "QUIT") == 0)) {
        netConsole_line(con, "* %.31s left", m->from);
    } else if (strcasecmp(m->command, "KICK") == 0) {
        netConsole_line(con, "* %.31s was kicked: %s", m->params[1],
                        m->params[2]);
    } else if (strcasecmp(m->command, "TOPIC") == 0) {
        dropColours(m->params[1]);
        netConsole_line(con, "* Topic: %s", m->params[1]);
    } else if (strcasecmp(m->command, "NICK") == 0) {
        netConsole_line(con, "* %.31s is now %.31s", m->from, m->params[0]);
        if (strcasecmp(m->from, irc->nick) == 0)
            setName(irc->nick, m->params[0], true);
    } else if (strcasecmp(m->command, "ERROR") == 0) {
        netConsole_line(con, "! %s", m->params[0]);
    }
}

static void takeReply(struct irc *irc, const struct ircMessage *m,
                      const unsigned long number, struct netConsole *con,
                      struct netOutput *out)
{
    char *last = m->params[(m->count > 0) ? (m->count - 1) : 0];

    if (number == RPL_WELCOME) {
        // Once: a server could have us send for ever
        if (irc->registered)
            return;
        irc->registered = true;
        // It may have cut the nick
        if (m->params[0][0] != '\0')
            setName(irc->nick, m->params[0], true);
        netConsole_line(con, "* You are %s", irc->nick);
        if (irc->channel[0] != '\0')
            netOutput_line(out, "JOIN %s", irc->channel);
    } else if ((number == ERR_NICKNAMEINUSE) && !irc->registered
               && (irc->renamed < RENAMES_MAX)) {
        const size_t len = strlen(irc->nick);
        irc->renamed++;
        // Some servers cut at 9: then the last one changes
        if (len < (IRC_NAME_SIZE - 1))
            strcpy(irc->nick + len, "_");
        netOutput_line(out, "NICK %s", irc->nick);
    } else if (number == RPL_TOPIC) {
        dropColours(last);
        netConsole_line(con, "* Topic: %s", last);
    } else if (number == RPL_NAMREPLY) {
        netConsole_line(con, "* Here: %s", last);
    } else if ((number >= ERR_FIRST) && (number <= ERR_LAST)) {
        netConsole_line(con, "! %s", last);
    }
}

static void takeLine(struct irc *irc, const uint32_t now,
                     struct netConsole *con, struct netOutput *out)
{
    struct ircMessage m;
    char *end;

    if (parse(irc->line, &m) == false)
        return;

    if (strcasecmp(m.command, "PING") == 0) {
        if (irc->ponged && ((now - irc->pongAt) < PONG_MS))
            return;
        irc->ponged = netOutput_line(out, "PONG :%s", m.params[0]);
        irc->pongAt = now;
        return;
    }
    if ((strcasecmp(m.command, "PRIVMSG") == 0)
        || (strcasecmp(m.command, "NOTICE") == 0)) {
        showText(irc, &m, con);
        return;
    }

    const unsigned long number = strtoul(m.command, &end, DECIMAL);
    if ((*end == '\0') && (m.command[0] >= '0') && (m.command[0] <= '9'))
        takeReply(irc, &m, number, con, out);
    else
        showEvent(irc, &m, con);
}

void irc_take(struct irc *irc, const char byte, const uint32_t now,
              struct netConsole *con, struct netOutput *out)
{
    if ((byte != '\n') && (byte != '\r')) {
        if (irc->len < (IRC_LINE_SIZE - 1))
            irc->line[irc->len++] = (byte != '\0') ? byte : ' ';
        return;
    }

    irc->line[irc->len] = '\0';
    irc->len = 0;
    if (irc->line[0] != '\0')
        takeLine(irc, now, con, out);
}

static void command(struct irc *irc, const char *text, struct netConsole *con,
                    struct netOutput *out)
{
    char word[8];
    const size_t len = strcspn(text, " ");
    const char *rest = text + len + strspn(text + len, " ");

    sniprintf(word, sizeof(word), "%.*s",
              (int)((len < sizeof(word)) ? len : (sizeof(word) - 1)), text);
    if (strcasecmp(word, "me") == 0) {
        netOutput_line(out,
                       "PRIVMSG %s :\x01"
                       "ACTION %s\x01",
                       irc->channel, rest);
        netConsole_line(con, "* %s %s", irc->nick, rest);
    } else if (strcasecmp(word, "msg") == 0) {
        char to[IRC_NAME_SIZE];
        const size_t name = strcspn(rest, " ");
        sniprintf(to, sizeof(to), "%.*s", (int)name, rest);
        rest += name + strspn(rest + name, " ");
        if ((to[0] == '\0') || (rest[0] == '\0'))
            return;
        netOutput_line(out, "PRIVMSG %s :%s", to, rest);
        netConsole_line(con, "to *%s* %s", to, rest);
    } else if (strcasecmp(word, "nick") == 0) {
        netOutput_line(out, "NICK %s", rest);
    } else if (strcasecmp(word, "join") == 0) {
        if (irc->channel[0] != '\0')
            netOutput_line(out, "PART %s", irc->channel);
        setName(irc->channel, rest, false);
        netOutput_line(out, "JOIN %s", irc->channel);
    } else if (strcasecmp(word, "quit") == 0) {
        netOutput_line(out, "QUIT :%s", rest);
    } else {
        netConsole_line(con, "! /me /msg /nick /join /quit");
    }
}

void irc_say(struct irc *irc, const char *text, struct netConsole *con,
             struct netOutput *out)
{
    if (text[0] == '\0')
        return;
    if (text[0] == '/') {
        command(irc, text + 1, con, out);
        return;
    }
    if (irc->channel[0] == '\0') {
        netConsole_line(con, "! /join a channel first");
        return;
    }

    netOutput_line(out, "PRIVMSG %s :%s", irc->channel, text);
    netConsole_line(con, "<%s> %s", irc->nick, text);
}

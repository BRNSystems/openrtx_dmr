/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_term.h"
#include "core/irc.h"
#include "core/net_console.h"
#include "core/net_shell.h"
#include "core/net_socket.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define READ_SIZE 64
#define READS 8 ///< Pieces read in one call.
#define TELNET_PORT 23
#define PORT_DIGITS 5
#define DECIMAL 10

struct netTerm {
    struct netConsole con;
    struct netOutput out;
    struct telnet telnet;
    uint8_t kind;  ///< enum netTermKind.
    uint8_t state; ///< enum netSocketState seen last.
    int16_t error;
    bool limited;
    bool changed;
    bool password;  ///< There is a challenge to answer.
    char challenge[NET_SHELL_DIGITS + 1];
    struct irc irc; ///< Last: only allocated for NET_TERM_IRC.
};

static struct netTerm *t;

/*
 * Take the port off the host.
 *
 * @return false if it makes no sense.
 */
static bool splitHost(const char *text, const uint8_t kind, char *host,
                      uint16_t *port)
{
    const size_t len = strcspn(text, ":");
    const char *digits = text + len + 1;

    if (len > NET_SOCKET_HOST_MAX)
        return false;
    memcpy(host, text, len);
    host[len] = '\0';

    if (text[len] == '\0') {
        *port = (kind == NET_TERM_IRC) ? IRC_PORT : TELNET_PORT;
        return true;
    }
    const size_t count = strspn(digits, "0123456789");
    if ((count == 0) || (count > PORT_DIGITS) || (digits[count] != '\0'))
        return false;
    const unsigned long value = strtoul(digits, NULL, DECIMAL);
    *port = value;
    return (value > 0) && (value <= UINT16_MAX);
}

int netTerm_open(const struct netTermTarget *target)
{
    const bool isIrc = (target->kind == NET_TERM_IRC);
    char host[NET_SOCKET_HOST_MAX + 1];
    uint16_t port;

    netTerm_close();
    if (splitHost(target->host, target->kind, host, &port) == false)
        return -EINVAL;

    struct netTerm *fresh = (struct netTerm *)calloc(
        1, isIrc ? sizeof(*fresh) : offsetof(struct netTerm, irc));
    if (fresh == NULL)
        return -ENOMEM;
    int ret = netSocket_open(target->link);
    if (ret == 0) {
        ret = netSocket_connect(
            host, port,
            (target->kind == NET_TERM_UDP) ? NET_SOCKET_UDP : NET_SOCKET_TCP);
        if (ret != 0)
            netSocket_close();
    }
    if (ret != 0) {
        free(fresh);
        return ret;
    }

    fresh->kind = target->kind;
    if (isIrc)
        irc_start(&fresh->irc, target->nick, target->channel, &fresh->out);
    t = fresh;
    return 0;
}

void netTerm_close(void)
{
    if (t == NULL)
        return;

    netSocket_close();
    free(t);
    t = NULL;
}

/*
 * After a line of the other side: whether it is a challenge.
 */
static void findChallenge(void)
{
    static const char greeting[] = NET_SHELL_GREETING;
    static const size_t len = sizeof(greeting) - 1;
    const struct netConsole *c = &t->con;
    size_t start = c->len - 1;

    while ((start > 0) && (c->text[start - 1] != '\n'))
        start--;

    const char *line = c->text + start;
    if (((c->len - 1 - start) != (len + NET_SHELL_DIGITS))
        || (strncmp(line, greeting, len) != 0)
        || (strspn(line + len, "0123456789abcdef") != NET_SHELL_DIGITS))
        return;

    memcpy(t->challenge, line + len, NET_SHELL_DIGITS);
    t->password = true;
}

static void takeByte(const uint8_t byte, const uint32_t now)
{
    if (t->kind == NET_TERM_IRC) {
        irc_take(&t->irc, byte, now, &t->con, &t->out);
        return;
    }
    if ((t->kind == NET_TERM_TELNET) && !telnet_take(&t->telnet, byte, &t->out))
        return;

    const uint16_t before = t->con.len;
    netConsole_put(&t->con, byte);
    if ((byte == '\n') && (t->con.len > 0) && (t->con.len != before)
        && (t->kind != NET_TERM_UDP))
        findChallenge();
}

bool netTerm_say(const char *text)
{
    char answer[NET_SHELL_DIGITS + 1];

    if ((t == NULL) || (t->state != NET_SOCKET_OPEN))
        return false;
    // Room for the longest line, whatever it becomes
    if (t->out.len > (NET_OUTPUT_SIZE / 2))
        return false;

    t->changed = true;
    if (t->kind == NET_TERM_IRC) {
        irc_say(&t->irc, text, &t->con, &t->out);
    } else if (t->password) {
        netShell_answer(text, t->challenge, answer);
        netOutput_line(&t->out, "%s", answer);
        t->password = false;
    } else if (t->kind == NET_TERM_UDP) {
        // One at a time: two lines would be one datagram
        if (t->out.len > 0)
            return false;
        netOutput_put(&t->out, text, strlen(text));
        netConsole_line(&t->con, "> %s", text);
    } else {
        netOutput_line(&t->out, "%s", text);
        netConsole_line(&t->con, "> %s", text);
    }

    return true;
}

static void sendOutput(void)
{
    const int len = netSocket_write(t->out.buf, t->out.len);

    if (len <= 0)
        return;
    t->out.len -= len;
    memmove(t->out.buf, t->out.buf + len, t->out.len);
}

bool netTerm_poll(const uint32_t now)
{
    struct netSocketStatus net;
    uint8_t buf[READ_SIZE];

    if (t == NULL)
        return false;

    netSocket_status(&net);
    if ((net.state != t->state) || (net.limited != t->limited))
        t->changed = true;
    t->state = net.state;
    t->error = net.error;
    t->limited = net.limited;

    for (uint8_t i = 0; i < READS; i++) {
        const size_t len = netSocket_read(buf, sizeof(buf));
        for (size_t k = 0; k < len; k++)
            takeByte(buf[k], now);
        if (len == 0)
            break;
        t->changed = true;
    }
    if (net.canWrite && (t->out.len > 0))
        sendOutput();

    const bool changed = t->changed;
    t->changed = false;
    return changed;
}

void netTerm_view(struct netTermView *view)
{
    memset(view, 0x00, sizeof(*view));
    view->text = "";
    view->note = "Not connected";
    view->over = true;
    if (t == NULL)
        return;

    view->text = t->con.text;
    view->open = (t->state == NET_SOCKET_OPEN);
    view->over = (t->state >= NET_SOCKET_DONE);
    view->password = t->password && view->open;
    view->limited = t->limited;
    switch (t->state) {
        case NET_SOCKET_OPEN:
            view->note = "Connected";
            break;
        case NET_SOCKET_DONE:
            view->note = "Closed";
            break;
        case NET_SOCKET_FAILED:
            view->note = netSocket_problem(t->error);
            break;
        case NET_SOCKET_RESOLVING:
            view->note = "Looking up the name";
            break;
        default:
            view->note = "Connecting";
            break;
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_SHELL_H
#define NET_SHELL_H

#include <stdbool.h>
#include <stdint.h>

#include "core/net_auth.h"
#include "core/net_console.h"
#include "core/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The command line of the radio on the network, docs/specs/net-clients.md,
 * Command line: the login and the commands, lines in and lines out. The
 * connection is net_talk.c's.
 */

#define NET_SHELL_GREETING "OpenRTX challenge: " ///< The digits follow.
#define NET_SHELL_DIGITS 32 ///< Of a challenge, and of its answer.

struct netShellSession {
    bool air;      ///< By radio: the password never as text, nothing changes.
    bool open;     ///< Logged in.
    bool readOnly; ///< With the password for reading.
    uint8_t wrong; ///< Wrong answers on this connection.
    char challenge[NET_SHELL_DIGITS + 1];
    char password[SETTINGS_NET_PASSWORD_MAX + 1]; ///< Logged in with.
};

/**
 * The answer to a challenge: it proves the password and does not show it.
 *
 * @param password: the network password of the radio.
 * @param challenge: NET_SHELL_DIGITS digits, as sent.
 * @param answer: NET_SHELL_DIGITS + 1 characters, filled.
 */
void netShell_answer(const char *password, const char *challenge, char *answer);

/**
 * @return true if the settings let someone log in.
 */
bool netShell_isOn(void);

/**
 * Greet who has connected.
 *
 * @param s: the session, set up.
 * @param air: it is by radio.
 * @param out: gets the challenge.
 */
void netShell_start(struct netShellSession *s, const bool air,
                    struct netOutput *out);

/**
 * Take a line. On the host link thread, without a lock: it runs commands.
 *
 * @param s: the session.
 * @param limit: the wrong passwords of all sessions.
 * @param line: the line, taken apart in place.
 * @param now: tick, ms.
 * @param out: gets the answer.
 * @return false if the connection ends after the answer.
 */
bool netShell_line(struct netShellSession *s, struct netAuthLimit *limit,
                   char *line, const uint32_t now, struct netOutput *out);

/**
 * @param s: the session.
 * @return false if it must end: the command line was turned off or the
 * password was changed.
 */
bool netShell_valid(const struct netShellSession *s);

#ifdef __cplusplus
}
#endif

#endif // NET_SHELL_H

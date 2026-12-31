/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_SHELL_H
#define NET_SHELL_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The command line of the radio on the network, docs/specs/net-clients.md,
 * Command line.
 */

#define NET_SHELL_GREETING "OpenRTX challenge: " ///< The digits follow.
#define NET_SHELL_DIGITS 32 ///< Of a challenge, and of its answer.

/**
 * The answer to a challenge: it proves the password and does not show it.
 *
 * @param password: the network password of the radio.
 * @param challenge: NET_SHELL_DIGITS digits, as sent.
 * @param answer: NET_SHELL_DIGITS + 1 characters, filled.
 */
void netShell_answer(const char *password, const char *challenge, char *answer);

#ifdef __cplusplus
}
#endif

#endif // NET_SHELL_H

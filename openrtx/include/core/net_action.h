/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_ACTION_H
#define NET_ACTION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the web page changes: the commands of the scripts
 * (core/script_cmd.h), through the gate of core/net_guard.h. On the host link
 * thread only.
 *
 * @param cmd: index of the command, scriptCmd_find().
 * @param args: arguments, each NUL terminated.
 * @param argc: how many, as scriptCmd_countOk() takes.
 * @return 0, -EACCES for what the page may not do, or the error of the
 * command.
 */
int netAction_run(const uint8_t cmd, const char *args, const size_t argc);

#ifdef __cplusplus
}
#endif

#endif // NET_ACTION_H

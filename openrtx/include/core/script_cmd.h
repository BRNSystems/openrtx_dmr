/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_CMD_H
#define SCRIPT_CMD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The commands of scripts, with the names and arguments of rtxctl.py,
 * turned into host link commands.
 */

#define SCRIPT_CMD_PAYLOAD 100 ///< Largest payload made.

/**
 * What a command became.
 */
struct scriptRequest {
    uint32_t holdMs;   ///< PTT: how long it is held. Else 0.
    const char *value; ///< Setting: its new value, in the arguments.
    size_t len;        ///< Bytes of the payload.
    uint16_t setting;  ///< Id of the setting, if value is not NULL.
    uint8_t cmd;       ///< enum hostlinkCmd, if value is NULL.
    uint8_t payload[SCRIPT_CMD_PAYLOAD];
};

/**
 * Find a command.
 *
 * @param name: its name.
 * @param len: bytes of the name.
 * @return its index, or -ENOENT.
 */
int scriptCmd_find(const char *name, const size_t len);

/**
 * @param cmd: index of the command.
 * @param argc: number of arguments.
 * @return true if it takes that many.
 */
bool scriptCmd_countOk(const uint8_t cmd, const size_t argc);

/**
 * Turn a command into a host link command, or a setting to change.
 *
 * @param cmd: index of the command.
 * @param args: arguments, each NUL terminated.
 * @param argc: how many, as scriptCmd_countOk() takes.
 * @param request: filled.
 * @return 0, -EINVAL for a bad argument, -ENOENT for an unknown setting.
 */
int scriptCmd_encode(const uint8_t cmd, const char *args, const size_t argc,
                     struct scriptRequest *request);

/**
 * @param mode: enum opmode.
 * @return its name in the mode command, "" for one without.
 */
const char *scriptCmd_modeName(const uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif // SCRIPT_CMD_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_GUARD_H
#define NET_GUARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What may be asked for over the network, docs/specs/net-services.md,
 * Security, whoever asks. Whatever it does not know is refused.
 */

/**
 * @param path: absolute path on the volume.
 * @return true if it may be read over the network: written in the one plain
 * way, without "//", "." or "..", and not a file that holds a password.
 */
bool netGuard_pathOk(const char *path);

/**
 * Commands of the host link over UDP, from someone with the password: all
 * but those that reach the settings files or the raw flash.
 *
 * @param cmd: enum hostlinkCmd.
 * @param arg: its payload.
 * @param len: bytes in arg.
 * @return true if it may run.
 */
bool netGuard_hostlink(const uint8_t cmd, const uint8_t *arg, const size_t len);

/**
 * Commands of the host link by radio, from someone with the password: those
 * that read, and with the setting for changes those of the web page. None
 * transmits, starts the bootloader or writes the flash or a file.
 *
 * @param cmd: enum hostlinkCmd.
 * @param arg: its payload.
 * @param len: bytes in arg.
 * @param changes: changes are allowed.
 * @return true if it may run.
 */
bool netGuard_air(const uint8_t cmd, const uint8_t *arg, const size_t len,
                  const bool changes);

/**
 * Commands of the web page and of the scripts that write pages: none
 * transmits, writes a file or changes the power.
 *
 * @param cmd: enum hostlinkCmd.
 * @param arg: its payload.
 * @param len: bytes in arg.
 * @return true if it may run.
 */
bool netGuard_page(const uint8_t cmd, const uint8_t *arg, const size_t len);

/**
 * @param id: setting id, core/settings_table.h.
 * @return true if the web page may change it: those of the scripts, less
 * those that make the radio write files.
 */
bool netGuard_settingWritable(const uint16_t id);

#ifdef __cplusplus
}
#endif

#endif // NET_GUARD_H

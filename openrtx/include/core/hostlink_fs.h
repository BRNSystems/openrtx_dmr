/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_FS_H
#define HOSTLINK_FS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Run a HOSTLINK_CMD_FS_* command of the host link (core/hostlink.h) on the
 * flash file system (core/fs.h), for the file commands of scripts/rtxctl.py.
 * Each command opens and closes what it uses, so a PC that goes away leaves
 * nothing open. Called from the host link thread.
 *
 * @param cmd: command, one of HOSTLINK_CMD_FS_*.
 * @param arg: command payload.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_FS_READ_MAX bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0 on success, a negative errno value otherwise.
 */
int hostlink_fsCommand(const uint8_t cmd, const uint8_t *arg, const size_t len,
                       uint8_t *resp, size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_FS_H

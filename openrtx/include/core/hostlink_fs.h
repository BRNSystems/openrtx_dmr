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
 * Each command opens and closes what it uses, but for the file being written:
 * it stays open from chunk to chunk, see HOSTLINK_CMD_FS_WRITE. Called from
 * the host link thread.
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

/**
 * Close the file being written, if there is one: before a command that is not
 * the next chunk, and at the end of the thread. An error is kept for the next
 * command on files. Called from the host link thread.
 */
void hostlink_fsRelease(void);

/**
 * Close the file being written when its PC went quiet. Called from the host
 * link thread, all the time.
 *
 * @param now: getTick().
 */
void hostlink_fsPoll(const long long now);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_FS_H

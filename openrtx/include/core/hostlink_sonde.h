/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_SONDE_H
#define HOSTLINK_SONDE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOSTLINK_SONDE_BYTES 41U ///< Response of HOSTLINK_CMD_SONDE.

/**
 * Run a HOSTLINK_CMD_SONDE command, from the host link thread.
 *
 * @param arg: command payload, the index of the sonde, 0 the last heard.
 * @param len: bytes in arg.
 * @param resp: response payload, room for HOSTLINK_SONDE_BYTES.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -EPERM outside the mode SONDE, -ENOENT past the last.
 */
int hostlink_sondeCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_SONDE_H

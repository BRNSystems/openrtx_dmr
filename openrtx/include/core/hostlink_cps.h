/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_CPS_H
#define HOSTLINK_CPS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Run HOSTLINK_CMD_CPS_READ (core/hostlink.h): read codeplug records through
 * the radio's cps_io driver, whatever its storage, for the migration of the
 * codeplug into files by scripts/rtxctl.py. Called from the host link
 * thread.
 *
 * @param arg: command payload.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_CPS_READ_MAX bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0 on success, a negative errno value otherwise.
 */
int hostlink_cpsRead(const uint8_t *arg, const size_t len, uint8_t *resp,
                     size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_CPS_H

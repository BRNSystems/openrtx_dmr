/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_NVM_H
#define HOSTLINK_NVM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Run a HOSTLINK_CMD_NVM_* command of the host link (core/hostlink.h) on the
 * radio's NVM table (interfaces/nvmem.h), for the backup and restore of
 * scripts/rtxctl.py. Called from the host link thread.
 *
 * @param cmd: command, one of HOSTLINK_CMD_NVM_*.
 * @param arg: command payload.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_NVM_READ_MAX bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0 on success, a negative errno value otherwise.
 */
int hostlink_nvmCommand(const uint8_t cmd, const uint8_t *arg, const size_t len,
                        uint8_t *resp, size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_NVM_H

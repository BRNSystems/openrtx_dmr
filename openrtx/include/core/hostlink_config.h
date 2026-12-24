/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_CONFIG_H
#define HOSTLINK_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_CONFIG, the first payload byte. The PC
 * changes the files of /config with the file commands, then asks the
 * radio to read them (docs/specs/config-files.md).
 */
// clang-format off
enum hostlinkConfigOp {
    HOSTLINK_CONFIG_RELOAD = 0x00, ///< Read settings.ini again.
};
// clang-format on

/**
 * Run a HOSTLINK_CMD_CONFIG command, from the host link thread.
 * HOSTLINK_CONFIG_RELOAD answers values applied (2), lines skipped (2) and
 * the number of the first skipped line (2), 0 for none.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for 6 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -ENOTSUP, -EBUSY while the UI queue is full, or the
 * error of the load: -ENOENT without a file, -ENODEV without a volume.
 */
int hostlink_configCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_CONFIG_H

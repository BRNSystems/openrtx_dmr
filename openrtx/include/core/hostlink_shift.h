/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_SHIFT_H
#define HOSTLINK_SHIFT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_SHIFT, the first payload byte.
 */
// clang-format off
enum hostlinkShiftOp {
    HOSTLINK_SHIFT_GET       = 0x00, ///< Settings, direction, offsets.
    HOSTLINK_SHIFT_SET       = 0x01, ///< Direction u8, offset u32 Hz.
    HOSTLINK_SHIFT_SETTINGS  = 0x02, ///< Region u8, auto shift u8.
    HOSTLINK_SHIFT_TX_STATUS = 0x03, ///< The TX status line's values.
};
// clang-format on

/**
 * Run a HOSTLINK_CMD_SHIFT command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for 24 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -ERANGE, -ENOTSUP.
 */
int hostlink_shiftCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_SHIFT_H

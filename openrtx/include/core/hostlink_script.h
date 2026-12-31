/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_SCRIPT_H
#define HOSTLINK_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_SCRIPT (core/hostlink.h), the first payload
 * byte. Payloads, then response payloads after the status; little endian.
 * Names are without the suffix and without a NUL.
 */
// clang-format off
enum hostlinkScriptOp {
    HOSTLINK_SCRIPT_STATUS = 0x00, ///< -, then running u8, start at power-on
                                   ///< u8, crashed u8, may transmit u8.
    HOSTLINK_SCRIPT_LIST = 0x01,   ///< Index u16, then running u8, autostart
                                   ///< u8, name. -ENOENT past the last.
    HOSTLINK_SCRIPT_START = 0x02,  ///< Name. With an error in the script the
                                   ///< response has its line u16 and text.
    HOSTLINK_SCRIPT_CHECK = 0x03,  ///< Name: compile only, as START.
    HOSTLINK_SCRIPT_STOP = 0x04,   ///< Name, empty for all.
    HOSTLINK_SCRIPT_AUTOSTART = 0x05, ///< On u8, name.
    HOSTLINK_SCRIPT_CLEAR = 0x06,  ///< Forget a crash at power-on.
    HOSTLINK_SCRIPT_OUTPUT = 0x07, ///< Position u32, then the new position
                                   ///< u32 and the text since the old one.
};
// clang-format on

/**
 * Run a HOSTLINK_CMD_SCRIPT command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte.
 * @param respLen: set to the bytes in resp, also on failure.
 * @return 0 or a negative errno value.
 */
int hostlink_scriptCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_SCRIPT_H

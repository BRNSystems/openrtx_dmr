/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_OOK_H
#define HOSTLINK_OOK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the mode OOK hears, over the host link (docs/specs/ook-rx.md).
 */

#define HOSTLINK_OOK_READ_MAX 252U ///< Samples or times in a response.

/**
 * Operations of HOSTLINK_CMD_OOK_RX, the first payload byte.
 */
enum hostlinkOokOp {
    /// -, then noise (2), level (2, signed), carrier (1), capture runs (1),
    /// devices (1), generation (4), times (4) and samples (4) read so far.
    HOSTLINK_OOK_STATUS = 0,
    /// Index (1), then age in ms (4), repeats (2), kind (1), flags (1), ID
    /// (4), temperature (2, signed), pulse (2), channel (1), humidity (1),
    /// protocol (1), argument (1), extra (1), the description.
    HOSTLINK_OOK_HEARD,
    /// First (2), then times (2 each, signed) of the last unknown frame.
    HOSTLINK_OOK_UNKNOWN,
    /// -: keep samples, from position 0. Ends without reads for 2 s.
    HOSTLINK_OOK_START,
    /// -: stop that.
    HOSTLINK_OOK_STOP,
    /// Position (4), then the position given (4) and samples (2 each).
    HOSTLINK_OOK_SAMPLES,
    /// The same for the times.
    HOSTLINK_OOK_TIMES,
    /// -: forget the devices.
    HOSTLINK_OOK_CLEAR,
};

/**
 * Run a HOSTLINK_CMD_OOK_RX command, from the host link thread.
 *
 * @param arg: command payload.
 * @param len: bytes in arg.
 * @param resp: response payload, room for 512 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -EPERM outside the mode OOK or with its receiver off,
 * -ENOENT past the last or without a capture, -ENOMEM.
 */
int hostlink_ookCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_OOK_H

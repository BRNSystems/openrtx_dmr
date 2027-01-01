/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_XFER_H
#define HOSTLINK_XFER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_XFER, the first payload byte
 * (docs/specs/file-transfer.md).
 */
// clang-format off
enum hostlinkXferOp {
    HOSTLINK_XFER_SEND   = 0x00, ///< DMR ID u32, path: send a file, or those of
                                 ///< a folder. It transmits.
    HOSTLINK_XFER_STATUS = 0x01, ///< Status of the last or current transfer; u8
                                 ///< 1: with HOSTLINK_XFER_FILES_BYTES.
    HOSTLINK_XFER_CANCEL = 0x02, ///< Cancel the transfer running.
    HOSTLINK_XFER_ZONE_OUT = 0x03, ///< Zone u16: write it to /share; path back.
    HOSTLINK_XFER_ZONE_IN  = 0x04, ///< Path: import a zone file; report back.
    HOSTLINK_XFER_SHARE = 0x05, ///< Talkgroup u32, spare percent u8, path. It
                                ///< transmits.
};
// clang-format on

/**
 * Status response: state u8 (enum filexferState), direction u8 (enum
 * xferDirection), chunk u16, count u16, retries u8, error i16 (minus an
 * enum hostlinkStatus value), peer u32, generation u32, then the file name, not terminated.
 */
#define HOSTLINK_XFER_STATUS_BYTES 17

/**
 * After the name, if asked for: NUL, number of the file u8, files u8 (0 for a
 * single one), refused u8, waiting u8 (1 after a break).
 */
#define HOSTLINK_XFER_FILES_BYTES 5

/**
 * Zone import response: channels added u16, reused u16, skipped u16, zone
 * number u16 (from 1).
 */
#define HOSTLINK_XFER_ZONE_IN_BYTES 8

/**
 * Run a HOSTLINK_CMD_XFER command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for 64 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -ENOTSUP off a DMR channel, -EPERM with TX off,
 * -EBUSY while a transfer runs, or the file system's error.
 */
int hostlink_xferCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_XFER_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_LOG_H
#define HOSTLINK_LOG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_LOG, the first payload byte.
 */
// clang-format off
enum hostlinkLogOp {
    HOSTLINK_LOG_INFO   = 0x00, ///< Count, appended, dropped, on.
    HOSTLINK_LOG_READ   = 0x01, ///< First u32, count u8: records.
    HOSTLINK_LOG_HEARD  = 0x02, ///< The Last Heard list.
    HOSTLINK_LOG_CLEAR  = 0x03, ///< Remove every record.
    HOSTLINK_LOG_ENABLE = 0x04, ///< Recording on u8, the setting.
    HOSTLINK_LOG_EVENTS = 0x05, ///< HOSTLINK_EVT_LOG on u8.
};
// clang-format on

#define HOSTLINK_LOG_READ_MAX 15 ///< Records of one HOSTLINK_LOG_READ.

/**
 * Run a HOSTLINK_CMD_LOG command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * 1 + 32 * HOSTLINK_LOG_READ_MAX bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -ENOTSUP, or the file system's error.
 */
int hostlink_logCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen);

/**
 * Payload of a HOSTLINK_EVT_LOG event, if one is due: events are on and a
 * record was appended since the last one. A burst of records sends only
 * the newest; the PC reads the others with HOSTLINK_LOG_READ.
 *
 * @param payload: destination, room for 36 bytes.
 * @return bytes in payload, 0 if no event is due.
 */
size_t hostlink_logEvent(uint8_t *payload);

/**
 * Stop the log events, as HOSTLINK_CMD_SET_EVENTS and a failed write stop
 * the others.
 */
void hostlink_logEventsOff(void);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_LOG_H

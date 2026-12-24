/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_FOXHUNT_H
#define HOSTLINK_FOXHUNT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_FOX_HUNT, the first payload byte.
 */
// clang-format off
enum hostlinkFoxOp {
    HOSTLINK_FOX_GET    = 0x00, ///< Level, maximum, position, settings.
    HOSTLINK_FOX_START  = 0x01, ///< Open the fox hunt screen.
    HOSTLINK_FOX_STOP   = 0x02, ///< Close it.
    HOSTLINK_FOX_RESET  = 0x03, ///< Forget the maximum.
    HOSTLINK_FOX_SET    = 0x04, ///< Beep, pitch [, volume, top, period].
    HOSTLINK_FOX_EVENTS = 0x05, ///< EVT_FOX_HUNT on u8 [, period u16 ms].
};
// clang-format on

#define HOSTLINK_FOX_EVENT_MS 600       ///< Default time between two events.
#define HOSTLINK_FOX_EVENT_MIN_MS 100   ///< Shortest period a PC may ask.
#define HOSTLINK_FOX_EVENT_MAX_MS 60000 ///< Longest period a PC may ask.

/**
 * Run a HOSTLINK_CMD_FOX_HUNT command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for 40 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -ERANGE, -EPERM, -EBUSY, -ENOTSUP.
 */
int hostlink_foxCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen);

/**
 * Payload of a HOSTLINK_EVT_FOX_HUNT event, if one is due: events are on,
 * the fox hunt is open and the event period, by default
 * HOSTLINK_FOX_EVENT_MS, has passed.
 *
 * @param payload: destination, room for 40 bytes.
 * @param now: current tick, ms.
 * @return bytes in payload, 0 if no event is due.
 */
size_t hostlink_foxEvent(uint8_t *payload, const long long now);

/**
 * Stop the fox hunt events, as HOSTLINK_CMD_SET_EVENTS and a failed write
 * stop the others.
 */
void hostlink_foxEventsOff(void);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_FOXHUNT_H

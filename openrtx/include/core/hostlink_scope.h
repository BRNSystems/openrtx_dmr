/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_SCOPE_H
#define HOSTLINK_SCOPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_SCOPE, the first payload byte.
 */
// clang-format off
enum hostlinkScopeOp {
    HOSTLINK_SCOPE_GET    = 0x00, ///< State and settings.
    HOSTLINK_SCOPE_START  = 0x01, ///< Open the scope, centre u32 (0: VFO).
    HOSTLINK_SCOPE_STOP   = 0x02, ///< Close the scope.
    HOSTLINK_SCOPE_SET    = 0x03, ///< Step, bins, waterfall [, variants].
    HOSTLINK_SCOPE_LISTEN = 0x04, ///< Listen on frequency u32, 0: sweep.
    HOSTLINK_SCOPE_READ   = 0x05, ///< The last full sweep.
    HOSTLINK_SCOPE_EVENTS = 0x06, ///< EVT_SCOPE on u8 [, period u16 ms].
};
// clang-format on

#define HOSTLINK_SCOPE_EVENT_MS 200       ///< Default time between two events.
#define HOSTLINK_SCOPE_EVENT_MIN_MS 50    ///< Shortest period a PC may ask.
#define HOSTLINK_SCOPE_EVENT_MAX_MS 60000 ///< Longest period a PC may ask.

/**
 * Run a HOSTLINK_CMD_SCOPE command (core/hostlink.h), from the host link
 * thread. Opening, closing and listening are carried out by the UI, after
 * the response.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for 160 bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -ERANGE, -EPERM, -EBUSY, -ENOENT, -ENOTSUP.
 */
int hostlink_scopeCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen);

/**
 * Payload of a HOSTLINK_EVT_SCOPE event, if one is due: events are on, a
 * sweep newer than the last one sent exists and the event period, by
 * default HOSTLINK_SCOPE_EVENT_MS, has passed.
 *
 * @param payload: destination, room for 160 bytes.
 * @param now: current tick, ms.
 * @return bytes in payload, 0 if no event is due.
 */
size_t hostlink_scopeEvent(uint8_t *payload, const long long now);

/**
 * Stop the scope events, as HOSTLINK_CMD_SET_EVENTS and a failed write stop
 * the others.
 */
void hostlink_scopeEventsOff(void);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_SCOPE_H

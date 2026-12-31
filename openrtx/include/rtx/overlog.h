/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OVERLOG_H
#define OVERLOG_H

#include "core/datetime.h"
#include "core/eventlog.h"
#include "rtx/rtx.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Over tracker of the event log, docs/specs/event-log.md: it watches the rtx
 * status at each rtx_task() and gives a record when a transmission, a
 * reception or a message is over.
 */

#define OVERLOG_HOLD_MS 1000 ///< Silence that ends a reception.
#define OVERLOG_MIN_MS 500   ///< Shorter overs are not recorded.

/**
 * State of the tracker. Zero it, or call overlog_reset(), before use.
 */
struct overLog {
    long long start;        ///< Tick the over began.
    long long heard;        ///< RX: tick the mode was last heard.
    struct eventRecord rec; ///< The over being followed.
    uint32_t smsGeneration; ///< Messages already recorded.
    uint32_t levels;        ///< RX: RSSI readings in levelSum.
    int32_t levelSum;       ///< RX: sum of them, dBm.
    uint8_t state;          ///< Idle, TX or RX.
};

/**
 * Forget the over in progress.
 *
 * @param ol: tracker.
 * @param smsGeneration: rtxStatus_t smsRxGeneration now, already seen.
 */
void overlog_reset(struct overLog *ol, const uint32_t smsGeneration);

/**
 * Follow the rtx status. At most one record is given per call; a second one
 * due at the same time comes at the next call.
 *
 * @param ol: tracker.
 * @param status: the rtx status after the OpMode's update.
 * @param rssi: RSSI now, dBm.
 * @param now: tick, ms.
 * @param time: UTC time now, read only when an over begins.
 * @param done: set to the record of an over that ended.
 * @return true when done holds a record.
 */
bool overlog_update(struct overLog *ol, const rtxStatus_t *status,
                    const rssi_t rssi, const long long now,
                    const datetime_t *time, struct eventRecord *done);

/**
 * Average level of a recorded reception (docs/specs/event-log.md).
 *
 * @param rec: a record.
 * @return the level in dBm, 0 when the record has none.
 */
int8_t overlog_average(const struct eventRecord *rec);

#ifdef __cplusplus
}
#endif

#endif // OVERLOG_H

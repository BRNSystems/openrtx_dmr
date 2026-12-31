/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FOX_HISTORY_H
#define FOX_HISTORY_H

#include "core/datatypes.h"
#include "core/gps.h"
#include "core/rssi.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Level of a fox hunt over time, docs/specs/comfort.md.
 */

#define FOX_HISTORY_COLUMNS 128        ///< Columns of the graph.
#define FOX_HISTORY_NOTHING (INT8_MIN) ///< Nothing was measured.

/**
 * The strongest levels, a ring of columns.
 */
struct foxHistory {
    uint32_t started;                  ///< Tick of the present column, ms.
    int8_t level[FOX_HISTORY_COLUMNS]; ///< dBm.
    uint8_t now;                       ///< The present column.
    uint8_t count;                     ///< Columns passed.
    uint8_t span;                      ///< enum foxHistorySpan.
    bool running;                      ///< The fields above are set.
};

/**
 * Add a level.
 *
 * @param h: all zero before the first one.
 * @param level: signal level, dBm.
 * @param span: enum foxHistorySpan, a change starts again.
 * @param now: tick, ms.
 */
void foxHistory_add(struct foxHistory *h, const rssi_t level,
                    const uint8_t span, const uint32_t now);

/**
 * A column.
 *
 * @param h: the history.
 * @param age: 0 for the present one, below FOX_HISTORY_COLUMNS.
 * @return dBm, or FOX_HISTORY_NOTHING.
 */
int8_t foxHistory_column(const struct foxHistory *h, const size_t age);

/**
 * @param span: enum foxHistorySpan.
 * @return its minutes.
 */
uint8_t foxHistory_minutes(const uint8_t span);

/**
 * What a line of the log tells.
 */
struct foxReading {
    uint32_t time;    ///< UTC, seconds since 2000, 0 if it is not known.
    freq_t frequency; ///< Hz.
    rssi_t level;     ///< dBm.
    const gps_t *gps; ///< NULL without a GPS.
};

/**
 * Write the log of a hunt, one line per second, some at a time. For the
 * device thread. The memory is on the heap while the log runs.
 *
 * @param on: a hunt is on, and is to be logged.
 * @param reading: the values now.
 * @param now: tick, ms.
 */
void foxLog_update(const bool on, const struct foxReading *reading,
                   const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // FOX_HISTORY_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPX_LOG_H
#define GPX_LOG_H

#include "core/gps.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * GPX track log: while the GPS has a fix, a point every settings_t gpxLog
 * period, kept in RAM and written GPX_LOG_BATCH at a time to the file of
 * its UTC day, gpx_path(). Points still in RAM are written when the fix is
 * lost, when the log is switched off and at shutdown.
 */

#define GPX_LOG_BATCH 8 ///< Points kept in RAM before a write.

/**
 * Take a point when one is due and write the batch when it is full. Call
 * from the GPS task after each update of the GPS data; a write waits for the
 * flash, once every GPX_LOG_BATCH points.
 *
 * @param gps: the GPS data.
 * @param mode: settings_t gpxLog, enum gpxLog.
 */
void gpxLog_update(const gps_t *gps, const uint8_t mode);

/**
 * Write the points kept in RAM. They are dropped even when the write fails,
 * so that a missing volume cannot fill the batch for good.
 *
 * @return 0, -ENODEV without a volume, or the error of the file system.
 */
int gpxLog_flush(void);

#ifdef __cplusplus
}
#endif

#endif // GPX_LOG_H

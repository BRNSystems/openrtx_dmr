/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OVER_REPORT_H
#define OVER_REPORT_H

#include "core/eventlog.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Report of an over: how long it was and how strong, from its record in the
 * event log, docs/specs/over-report.md.
 */

#define OVER_REPORT_LINE_SIZE 40   ///< Bytes of overReport_line().
#define OVER_REPORT_LENGTH_SIZE 12 ///< Bytes of overReport_length().

/**
 * The length of an over: "4.2 s", or "2:05" from a minute on.
 *
 * @param buf: the text.
 * @param size: its bytes, OVER_REPORT_LENGTH_SIZE hold any.
 * @param tenths: the length, 0.1 s.
 */
void overReport_length(char *buf, const size_t size, const uint16_t tenths);

/**
 * The report in one line: "4.2 s avg -95 max -88 dBm".
 *
 * @param buf: the text.
 * @param size: its bytes, OVER_REPORT_LINE_SIZE hold any.
 * @param rec: a reception; its average may be unknown.
 */
void overReport_line(char *buf, const size_t size,
                     const struct eventRecord *rec);

/**
 * Find the newest reception.
 *
 * @param recs: records, newest first.
 * @param count: how many.
 * @return the first reception, or NULL.
 */
const struct eventRecord *overReport_newest(const struct eventRecord *recs,
                                            const size_t count);

/**
 * How long the report stays on the main screen.
 *
 * @param choice: enum overReport.
 * @return milliseconds, 0 for no end of its own.
 */
uint32_t overReport_shownMs(const uint8_t choice);

#ifdef __cplusplus
}
#endif

#endif // OVER_REPORT_H

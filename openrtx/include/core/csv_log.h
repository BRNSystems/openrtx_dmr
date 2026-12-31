/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CSV_LOG_H
#define CSV_LOG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Logs in tables of the volume, one line per reading.
 */

#define CSV_LOG_TIME_SIZE 21         ///< Bytes of a time, NUL included.
#define CSV_LOG_MAX (256UL * 1024UL) ///< Largest file, bytes.

/**
 * Add lines to a table in /log. A file of CSV_LOG_MAX is renamed to
 * <name>.old, in place of the last one, and a new one starts.
 *
 * @param name: file name without its .csv, up to 16 characters.
 * @param header: first line of a new file, with its line end.
 * @param text: the lines.
 * @return 0, or a negative errno value.
 */
int csvLog_append(const char *name, const char *header, const char *text);

/**
 * The first column: a time as 2026-12-31T12:00:00Z.
 *
 * @param buf: CSV_LOG_TIME_SIZE bytes; empty for a time of 0.
 * @param time: UTC, seconds since 2000, 0 if the clock was never set.
 */
void csvLog_time(char *buf, const uint32_t time);

#ifdef __cplusplus
}
#endif

#endif // CSV_LOG_H

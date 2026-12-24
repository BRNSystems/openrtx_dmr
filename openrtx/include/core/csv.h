/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CSV_H
#define CSV_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Comma separated values as RFC 4180 writes them: a field holding a comma,
 * a quote or a leading or trailing space is quoted, a quote inside doubled.
 */

/**
 * Split a line into its fields, in place: quotes are removed and commas
 * become NULs.
 *
 * @param line: the line, changed.
 * @param fields: set to the start of each field.
 * @param max: room in fields; fields past it are dropped.
 * @return number of fields, or -EINVAL for a quote left open.
 */
int csv_split(char *line, char **fields, const size_t max);

/**
 * Append a field to a line, quoted if needed, with a comma before it
 * unless the line is empty.
 *
 * @param line: NUL terminated line.
 * @param size: bytes of line.
 * @param text: the field.
 * @return 0, -ENOSPC if it does not fit (the line is then cut).
 */
int csv_append(char *line, const size_t size, const char *text);

#ifdef __cplusplus
}
#endif

#endif // CSV_H

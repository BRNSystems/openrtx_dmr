/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPX_H
#define GPX_H

#include "core/datetime.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text of a GPX 1.1 track: the header, one line per track point and the
 * footer. A file is the header, its points and the footer, so that it is
 * valid after every write; new points overwrite the footer and add it again.
 */

#define GPX_DIR "/gpx"    ///< Directory of the track files.
#define GPX_POINT_MAX 128 ///< Bytes of a point line, NUL included.
#define GPX_PATH_MAX 24   ///< Bytes of a gpx_path() path, NUL included.

/**
 * One track point.
 */
struct gpxPoint {
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
    int16_t altitude;  ///< Metres above mean sea level.
    datetime_t time;   ///< UTC, year 2000 to 2099.
};

/**
 * @return the header, a NUL terminated string.
 */
const char *gpx_header(void);

/**
 * @return the footer, a NUL terminated string.
 */
const char *gpx_footer(void);

/**
 * Format the line of a track point.
 *
 * @param buf: destination, GPX_POINT_MAX bytes.
 * @param point: the point.
 * @return length of the line, NUL excluded.
 */
size_t gpx_point(char *buf, const struct gpxPoint *point);

/**
 * Path of the file of a UTC day, "/gpx/YYYYMMDD.gpx".
 *
 * @param buf: destination, GPX_PATH_MAX bytes.
 * @param time: a time of that day.
 */
void gpx_path(char *buf, const datetime_t *time);

#ifdef __cplusplus
}
#endif

#endif // GPX_H

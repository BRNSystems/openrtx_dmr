/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WAYPOINTS_H
#define WAYPOINTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Waypoints in a CSV file on the flash file system, one per line, so that
 * they can be edited on a computer:
 *
 *     name,latitude,longitude
 *     Home,48.148600,17.107700
 *
 * Latitude and longitude are decimal degrees, north and east positive, with
 * six decimals at most. A line starting with # and the header line are
 * skipped; a line that is not a waypoint is skipped and logged.
 */

#define WAYPOINTS_DIR "/gps"                ///< Directory of the file.
#define WAYPOINTS_FILE "/gps/waypoints.csv" ///< The waypoints.
#define WAYPOINTS_MAX 64U                   ///< Waypoints read, at most.
#define WAYPOINTS_LINE_SIZE 64U             ///< Longest line, with NUL.
#define WAYPOINT_NAME_SIZE 17U              ///< Name of a waypoint, with NUL.

/**
 * A waypoint.
 */
struct waypoint {
    int32_t latitude;              ///< Millionths of a degree, north positive.
    int32_t longitude;             ///< Millionths of a degree, east positive.
    char name[WAYPOINT_NAME_SIZE]; ///< Not empty.
};

/**
 * Waypoints read from the file, on the heap.
 */
struct waypoints {
    struct waypoint *point; ///< count waypoints, NULL for none.
    size_t count;           ///< Number of waypoints.
    uint16_t skipped;       ///< Lines of the file refused.
};

/**
 * Parse a latitude, or a longitude, in decimal degrees.
 *
 * @param text: NUL terminated number.
 * @param value: filled with millionths of a degree.
 * @return 0, -EINVAL for anything else or a number out of range.
 */
int waypoints_parseLatitude(const char *text, int32_t *value);
int waypoints_parseLongitude(const char *text, int32_t *value);

/**
 * Parse one line of the file.
 *
 * @param line: NUL terminated line, changed in place.
 * @param point: filled with the waypoint.
 * @return 0 for a waypoint, 1 for a comment, an empty or the header line,
 * -EINVAL for a line that is not a waypoint.
 */
int waypoints_parseLine(char *line, struct waypoint *point);

/**
 * Write a waypoint as a line of the file, without the newline.
 *
 * @param point: the waypoint.
 * @param line: output buffer.
 * @param size: its bytes, WAYPOINTS_LINE_SIZE is enough.
 * @return 0, -ENOSPC if the line was cut.
 */
int waypoints_formatLine(const struct waypoint *point, char *line,
                         const size_t size);

/**
 * Read the file, replacing what list held.
 *
 * @param list: the waypoints; empty on an error.
 * @return 0, also without the file, -ENOMEM, or the file system's error.
 */
int waypoints_load(struct waypoints *list);

/**
 * Write the file whole, the header line first.
 *
 * @param list: the waypoints.
 * @return 0, or the file system's error (the old file then stays).
 */
int waypoints_save(struct waypoints *list);

/**
 * Release the waypoints of a list, which is left empty.
 *
 * @param list: the waypoints.
 */
void waypoints_free(struct waypoints *list);

/**
 * Append a waypoint to a list.
 *
 * @param list: the waypoints.
 * @param point: copied at the end.
 * @return 0, -ENOSPC past WAYPOINTS_MAX, -ENOMEM.
 */
int waypoints_append(struct waypoints *list, const struct waypoint *point);

/**
 * Remove a waypoint from a list.
 *
 * @param list: the waypoints.
 * @param index: below list->count.
 */
void waypoints_remove(struct waypoints *list, const size_t index);

/**
 * Give a waypoint of a list another name.
 *
 * @param list: the waypoints.
 * @param index: below list->count.
 * @param name: NUL terminated; spaces around it do not count.
 * @return 0, or -EINVAL for a name that would not be read again from the
 * file: empty, too long, or like a comment or the header line.
 */
int waypoints_rename(struct waypoints *list, const size_t index,
                     const char *name);

/**
 * Add a waypoint named "WP" and the first free number to the file.
 *
 * @param latitude: millionths of a degree.
 * @param longitude: millionths of a degree.
 * @param point: filled with the waypoint.
 * @return 0, or the error of waypoints_load(), waypoints_append() or
 * waypoints_save().
 */
int waypoints_mark(const int32_t latitude, const int32_t longitude,
                   struct waypoint *point);

#ifdef __cplusplus
}
#endif

#endif // WAYPOINTS_H

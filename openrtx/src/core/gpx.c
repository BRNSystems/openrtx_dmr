/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/gpx.h"
#include <stdio.h>
#include <stdlib.h>

#define MICRO 1000000L  ///< Millionths in a degree.
#define YEAR_BASE 2000u ///< datetime_t years count from here.

static const char header[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                             "<gpx version=\"1.1\" creator=\"OpenRTX\" "
                             "xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
                             "<trk><trkseg>\n";

static const char footer[] = "</trkseg></trk>\n</gpx>\n";

const char *gpx_header(void)
{
    return header;
}

const char *gpx_footer(void)
{
    return footer;
}

/*
 * Sign of a coordinate, so that -0.5 degrees does not lose its minus with
 * the integer part.
 */
static const char *sign(const int32_t value)
{
    return (value < 0) ? "-" : "";
}

size_t gpx_point(char *buf, const struct gpxPoint *point)
{
    const long lat = labs((long)point->latitude);
    const long lon = labs((long)point->longitude);
    const datetime_t *t = &point->time;

    int len = snprintf(buf, GPX_POINT_MAX,
                       "<trkpt lat=\"%s%ld.%06ld\" lon=\"%s%ld.%06ld\">"
                       "<ele>%d</ele>"
                       "<time>%04u-%02u-%02uT%02u:%02u:%02uZ</time>"
                       "</trkpt>\n",
                       sign(point->latitude), lat / MICRO, lat % MICRO,
                       sign(point->longitude), lon / MICRO, lon % MICRO,
                       point->altitude, YEAR_BASE + t->year, (unsigned)t->month,
                       (unsigned)t->date, (unsigned)t->hour,
                       (unsigned)t->minute, (unsigned)t->second);

    return (size_t)len;
}

void gpx_path(char *buf, const datetime_t *time)
{
    snprintf(buf, GPX_PATH_MAX, GPX_DIR "/%04u%02u%02u.gpx",
             YEAR_BASE + time->year, (unsigned)time->month,
             (unsigned)time->date);
}

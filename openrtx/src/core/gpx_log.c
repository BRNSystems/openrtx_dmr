/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/gpx_log.h"
#include "core/gpx.h"
#include "core/fs.h"
#include "core/settings.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define SECONDS_PER_DAY 86400u
#define FOOTER_MAX 32 ///< Bytes read back to find the footer.

/// Seconds between points, by enum gpxLog.
static const uint8_t periods[] = { 0, 10, 30, 60 };

BUILD_ASSERT(ARRAY_SIZE(periods) == GPX_LOG_MODES, everyModeHasAPeriod);

static struct gpxPoint points[GPX_LOG_BATCH];
static uint32_t lastSecond; ///< Second of the day of the last point.
static uint8_t count;       ///< Points kept.
static bool tracking;       ///< A point was taken during this fix.

static uint32_t secondOfDay(const datetime_t *t)
{
    return (((uint32_t)t->hour * 60u) + t->minute) * 60u + t->second;
}

static bool sameDay(const datetime_t *a, const datetime_t *b)
{
    return (a->date == b->date) && (a->month == b->month)
        && (a->year == b->year);
}

static int writeText(struct fsFile *file, const char *text, const size_t len)
{
    int written = fs_write(file, text, len);
    if (written < 0)
        return written;

    return ((size_t)written == len) ? 0 : -EIO;
}

static int openFile(struct fsFile **file, const char *path)
{
    const uint8_t flags = FS_O_READ | FS_O_WRITE | FS_O_CREATE;

    int ret = fs_open(file, path, flags);
    if (ret == -ENOENT) {
        ret = fs_mkdir(GPX_DIR);
        if ((ret == 0) || (ret == -EEXIST))
            ret = fs_open(file, path, flags);
    }

    return ret;
}

/*
 * Place the file position where the points go: after the header of a new
 * file, over the footer of one that ends with it, else at the end.
 */
static int seekToPoints(struct fsFile *file)
{
    const char *footer = gpx_footer();
    const size_t footerLen = strlen(footer);
    char tail[FOOTER_MAX];

    int size = fs_size(file);
    if (size < 0)
        return size;

    if (size == 0)
        return writeText(file, gpx_header(), strlen(gpx_header()));

    uint32_t pos = (uint32_t)size;
    if ((size_t)size >= footerLen) {
        int ret = fs_seek(file, pos - footerLen);
        if (ret < 0)
            return ret;

        ret = fs_read(file, tail, footerLen);
        if ((ret == (int)footerLen) && (memcmp(tail, footer, footerLen) == 0))
            pos -= footerLen;
    }

    return fs_seek(file, pos);
}

static int writeDay(const struct gpxPoint *day, const size_t n)
{
    char path[GPX_PATH_MAX];
    char line[GPX_POINT_MAX];
    struct fsFile *file;

    gpx_path(path, &day[0].time);

    int ret = openFile(&file, path);
    if (ret < 0)
        return ret;

    ret = seekToPoints(file);
    for (size_t i = 0; (ret == 0) && (i < n); i++)
        ret = writeText(file, line, gpx_point(line, &day[i]));

    if (ret == 0)
        ret = writeText(file, gpx_footer(), strlen(gpx_footer()));

    int closed = fs_close(file);
    if (ret == 0)
        ret = closed;

    return ret;
}

int gpxLog_flush(void)
{
    int ret = 0;
    size_t first = 0;

    if ((count > 0) && (!fs_isMounted()))
        ret = -ENODEV;

    while ((ret == 0) && (first < count)) {
        size_t last = first + 1;
        while ((last < count)
               && sameDay(&points[first].time, &points[last].time))
            last++;

        ret = writeDay(&points[first], last - first);
        first = last;
    }

    count = 0;
    return ret;
}

void gpxLog_update(const gps_t *gps, const uint8_t mode)
{
    // RMC gives the date: none yet, no file to put the point in
    if ((mode == GPX_LOG_OFF) || (mode >= GPX_LOG_MODES)
        || (!gps_hasPosition(gps)) || (gps->timestamp.month == 0)) {
        tracking = false;
        if (count > 0)
            gpxLog_flush();
        return;
    }

    const uint32_t now = secondOfDay(&gps->timestamp);
    if (tracking) {
        uint32_t elapsed = (now + SECONDS_PER_DAY - lastSecond)
                         % SECONDS_PER_DAY;
        if (elapsed < periods[mode])
            return;
    }

    tracking = true;
    lastSecond = now;

    struct gpxPoint *point = &points[count++];
    point->latitude = gps->latitude;
    point->longitude = gps->longitude;
    point->altitude = gps->altitude;
    point->time = gps->timestamp;

    if (count == GPX_LOG_BATCH)
        gpxLog_flush();
}

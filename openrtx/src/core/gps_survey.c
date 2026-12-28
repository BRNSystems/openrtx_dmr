/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/gps_survey.h"
#include "core/channel_text.h"
#include "core/fs.h"
#include "core/settings.h"
#include "core/utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER "time,latitude,longitude,frequency,mode,rssi,open\n"
#define SECONDS_PER_DAY 86400U
#define YEAR_BASE 2000U
#define MICRO 1000000UL
#define GAP_MAX 10U ///< Longest pause between readings of a line, seconds.
#define LINE_MAX_SIZE 96U ///< Bytes of a line, NUL included.

/**
 * A line of the file.
 */
struct surveyPoint {
    int32_t latitude;  ///< Millionths of a degree.
    int32_t longitude; ///< Millionths of a degree.
    freq_t frequency;  ///< Hz.
    datetime_t time;   ///< UTC.
    int16_t rssi;      ///< Mean level, dBm.
    uint8_t mode;      ///< enum opmode.
    bool open;         ///< The squelch opened.
};

/**
 * Readings since the last line.
 */
struct surveyMean {
    int32_t sum;      ///< Of the levels, dBm.
    uint32_t count;   ///< Readings.
    uint32_t started; ///< Second of the day of the first reading.
    uint32_t updated; ///< Second of the day of the last reading.
    freq_t frequency; ///< They were made on.
    uint8_t mode;     ///< They were made in.
    bool open;        ///< The squelch was open in one of them.
    bool running;     ///< The fields above are set.
};

/// Seconds between lines, by enum gpsSurvey.
static const uint8_t periods[] = { 0, 2, 5, 15 };

BUILD_ASSERT(ARRAY_SIZE(periods) == GPS_SURVEY_MODES, everySurveyHasAPeriod);

static struct surveyPoint points[GPS_SURVEY_BATCH];
static size_t pointCount;
static struct surveyMean mean;

static uint32_t secondOfDay(const datetime_t *t)
{
    return (((uint32_t)t->hour * 60U) + t->minute) * 60U + t->second;
}

static bool sameDay(const datetime_t *a, const datetime_t *b)
{
    return (a->date == b->date) && (a->month == b->month)
        && (a->year == b->year);
}

void gpsSurvey_path(char *buf, const datetime_t *time)
{
    snprintf(buf, GPS_SURVEY_PATH_MAX, GPS_SURVEY_DIR "/%04u%02u%02u.csv",
             YEAR_BASE + time->year, (unsigned)time->month,
             (unsigned)time->date);
}

static const char *sign(const int32_t value)
{
    return (value < 0) ? "-" : "";
}

static size_t formatPoint(char *buf, const struct surveyPoint *p)
{
    const datetime_t *t = &p->time;
    const unsigned long lat = labs((long)p->latitude);
    const unsigned long lon = labs((long)p->longitude);

    int len = snprintf(buf, LINE_MAX_SIZE, "%04u-%02u-%02uT%02u:%02u:%02uZ,",
                       YEAR_BASE + t->year, (unsigned)t->month,
                       (unsigned)t->date, (unsigned)t->hour,
                       (unsigned)t->minute, (unsigned)t->second);
    len += snprintf(buf + len, LINE_MAX_SIZE - len,
                    "%s%lu.%06lu,%s%lu.%06lu,%lu,%s,%d,%d\n", sign(p->latitude),
                    lat / MICRO, lat % MICRO, sign(p->longitude), lon / MICRO,
                    lon % MICRO, (unsigned long)p->frequency,
                    chtext_modeName(p->mode), p->rssi, p->open ? 1 : 0);

    return (size_t)len;
}

static int writeText(struct fsFile *file, const char *text, const size_t len)
{
    const int written = fs_write(file, text, len);
    if (written < 0)
        return written;

    return ((size_t)written == len) ? 0 : -EIO;
}

static int openFile(struct fsFile **file, const char *path)
{
    const uint8_t flags = FS_O_WRITE | FS_O_CREATE | FS_O_APPEND;

    int ret = fs_open(file, path, flags);
    if (ret == -ENOENT) {
        ret = fs_mkdir(GPS_SURVEY_DIR);
        if ((ret == 0) || (ret == -EEXIST))
            ret = fs_open(file, path, flags);
    }

    return ret;
}

static int writeDay(const struct surveyPoint *day, const size_t n)
{
    char path[GPS_SURVEY_PATH_MAX];
    char line[LINE_MAX_SIZE];
    struct fsFile *file;

    gpsSurvey_path(path, &day[0].time);
    int ret = openFile(&file, path);
    if (ret < 0)
        return ret;

    const int size = fs_size(file);
    ret = (size < 0) ? size : 0;
    if (size == 0)
        ret = writeText(file, HEADER, strlen(HEADER));
    for (size_t i = 0; (ret == 0) && (i < n); i++)
        ret = writeText(file, line, formatPoint(line, &day[i]));

    const int closed = fs_close(file);
    return (ret == 0) ? closed : ret;
}

int gpsSurvey_flush(void)
{
    int ret = 0;
    size_t first = 0;

    if ((pointCount > 0) && !fs_isMounted())
        ret = -ENODEV;

    while ((ret == 0) && (first < pointCount)) {
        size_t last = first + 1;
        while ((last < pointCount)
               && sameDay(&points[first].time, &points[last].time))
            last++;

        ret = writeDay(&points[first], last - first);
        first = last;
    }

    pointCount = 0;
    return ret;
}

static void startMean(const struct surveyReading *reading, const uint32_t now)
{
    memset(&mean, 0, sizeof(mean));
    mean.started = now;
    mean.updated = now;
    mean.frequency = reading->frequency;
    mean.mode = reading->mode;
    mean.running = true;
}

static uint32_t secondsSince(const uint32_t then, const uint32_t now)
{
    return (now + SECONDS_PER_DAY - then) % SECONDS_PER_DAY;
}

static void addPoint(const gps_t *gps)
{
    struct surveyPoint *point = &points[pointCount];

    point->latitude = gps->latitude;
    point->longitude = gps->longitude;
    point->time = gps->timestamp;
    point->frequency = mean.frequency;
    point->mode = mean.mode;
    point->rssi = (int16_t)(mean.sum / (int32_t)mean.count);
    point->open = mean.open;
    pointCount++;

    if (pointCount == GPS_SURVEY_BATCH)
        gpsSurvey_flush();
}

void gpsSurvey_update(const gps_t *gps, const struct surveyReading *reading,
                      const uint8_t mode)
{
    // RMC gives the date: none yet, no file to put the line in
    if ((mode == GPS_SURVEY_OFF) || (mode >= GPS_SURVEY_MODES)
        || !gps_hasPosition(gps) || (gps->timestamp.month == 0)) {
        mean.running = false;
        if (pointCount > 0)
            gpsSurvey_flush();
        return;
    }

    if (!reading->receiving) {
        mean.running = false;
        return;
    }

    // The level may still be the old channel's: the first one is not counted
    const uint32_t now = secondOfDay(&gps->timestamp);
    if (!mean.running || (mean.frequency != reading->frequency)
        || (mean.mode != reading->mode)
        || (secondsSince(mean.updated, now) > GAP_MAX)) {
        startMean(reading, now);
        return;
    }

    mean.sum += reading->rssi;
    mean.count++;
    mean.updated = now;
    mean.open = mean.open || reading->open;

    if (secondsSince(mean.started, now) < periods[mode])
        return;

    addPoint(gps);
    startMean(reading, now);
}

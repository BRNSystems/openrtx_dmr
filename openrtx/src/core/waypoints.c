/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/waypoints.h"
#include "core/csv.h"
#include "core/text_file.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMP_PATH WAYPOINTS_FILE ".tmp"
#define HEADER "name,latitude,longitude"
#define GROW_STEP 8U    ///< Waypoints added to the array at a time.
#define DEGREE 1000000  ///< Units of a degree.
#define DECIMALS 6      ///< Decimals of a degree in the file.
#define NUMBER_SIZE 16U ///< Longest number, with NUL.
#define LATITUDE_MAX 90 ///< Degrees.
#define LONGITUDE_MAX 180

/**
 * Columns of a line.
 */
enum column {
    COL_NAME = 0,
    COL_LATITUDE,
    COL_LONGITUDE,
    COL_COUNT,
};

/**
 * What a read of the file builds.
 */
struct loader {
    struct waypoints *list;   ///< Waypoints read.
    struct textReport report; ///< Lines counted.
    int ret;                  ///< First error that stops the read.
};

/*
 * Decimal degrees within max either side of 0, as millionths.
 */
static int parseDegrees(const char *text, const int32_t max, int32_t *value)
{
    const bool negative = (text[0] == '-');
    int32_t units = 0;
    int decimals = -1;
    bool digits = false;

    if ((text[0] == '-') || (text[0] == '+'))
        text++;

    for (; *text != '\0'; text++) {
        if ((*text == '.') && (decimals < 0)) {
            decimals = 0;
            continue;
        }
        if (!isdigit((unsigned char)*text))
            return -EINVAL;

        digits = true;
        // Finer than 0.1 m, as map programs write them: not kept
        if (decimals == DECIMALS)
            continue;

        units = (units * 10) + (*text - '0');
        if (decimals >= 0)
            decimals++;
        else if (units > max)
            return -EINVAL;
    }

    if (!digits)
        return -EINVAL;

    for (int i = (decimals < 0) ? 0 : decimals; i < DECIMALS; i++)
        units *= 10;
    if (units > (max * DEGREE))
        return -EINVAL;

    *value = negative ? -units : units;
    return 0;
}

int waypoints_parseLatitude(const char *text, int32_t *value)
{
    return parseDegrees(text, LATITUDE_MAX, value);
}

int waypoints_parseLongitude(const char *text, int32_t *value)
{
    return parseDegrees(text, LONGITUDE_MAX, value);
}

int waypoints_parseLine(char *line, struct waypoint *point)
{
    char *field[COL_COUNT];

    while (*line == ' ')
        line++;
    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;

    if (csv_split(line, field, ARRAY_SIZE(field)) < COL_COUNT)
        return -EINVAL;
    if (strcmp(field[COL_NAME], "name") == 0)
        return 1;

    const size_t len = strlen(field[COL_NAME]);
    if ((len == 0) || (len >= sizeof(point->name)))
        return -EINVAL;

    memset(point, 0, sizeof(*point));
    memcpy(point->name, field[COL_NAME], len);
    if (parseDegrees(field[COL_LATITUDE], LATITUDE_MAX, &point->latitude) < 0)
        return -EINVAL;

    return parseDegrees(field[COL_LONGITUDE], LONGITUDE_MAX, &point->longitude);
}

static int appendDegrees(char *line, const size_t size, const int32_t value)
{
    const unsigned long units = labs((long)value);
    char text[NUMBER_SIZE];

    snprintf(text, sizeof(text), "%s%lu.%06lu", (value < 0) ? "-" : "",
             units / DEGREE, units % DEGREE);
    return csv_append(line, size, text);
}

int waypoints_formatLine(const struct waypoint *point, char *line,
                         const size_t size)
{
    int ret = 0;

    line[0] = '\0';
    ret |= csv_append(line, size, point->name);
    ret |= appendDegrees(line, size, point->latitude);
    ret |= appendDegrees(line, size, point->longitude);

    return (ret != 0) ? -ENOSPC : 0;
}

void waypoints_free(struct waypoints *list)
{
    free(list->point);
    list->point = NULL;
    list->count = 0;
}

int waypoints_append(struct waypoints *list, const struct waypoint *point)
{
    if (list->count >= WAYPOINTS_MAX)
        return -ENOSPC;

    if ((list->count % GROW_STEP) == 0U) {
        const size_t room = list->count + GROW_STEP;
        void *grown = realloc(list->point, room * sizeof(*list->point));
        if (grown == NULL)
            return -ENOMEM;
        list->point = grown;
    }

    list->point[list->count] = *point;
    list->count++;
    return 0;
}

void waypoints_remove(struct waypoints *list, const size_t index)
{
    memmove(&list->point[index], &list->point[index + 1U],
            (list->count - index - 1U) * sizeof(*list->point));
    list->count--;
}

int waypoints_rename(struct waypoints *list, const size_t index,
                     const char *name)
{
    char line[WAYPOINTS_LINE_SIZE];
    struct waypoint named = list->point[index];
    struct waypoint read;

    name += strspn(name, " ");
    size_t length = strlen(name);
    while ((length > 0) && (name[length - 1U] == ' '))
        length--;
    if ((length == 0) || (length >= sizeof(named.name)))
        return -EINVAL;

    memset(named.name, 0, sizeof(named.name));
    memcpy(named.name, name, length);
    if ((waypoints_formatLine(&named, line, sizeof(line)) < 0)
        || (waypoints_parseLine(line, &read) != 0)
        || (strcmp(read.name, named.name) != 0))
        return -EINVAL;

    list->point[index] = named;
    return 0;
}

static void onLine(void *ctx, char *line, uint16_t lineNo)
{
    struct loader *ld = ctx;
    struct waypoint point;

    int ret = (line != NULL) ? waypoints_parseLine(line, &point) : -E2BIG;
    if (ret == 0) {
        ret = waypoints_append(ld->list, &point);
        if ((ret == -ENOMEM) && (ld->ret == 0))
            ld->ret = ret;
    }

    textFile_count(&ld->report, ret, WAYPOINTS_FILE, lineNo);
}

int waypoints_load(struct waypoints *list)
{
    char line[WAYPOINTS_LINE_SIZE];
    struct loader ld = { .list = list };

    waypoints_free(list);
    list->skipped = 0;
    int ret = textFile_read(WAYPOINTS_FILE, line, sizeof(line), onLine, &ld);
    if (ret == -ENOENT)
        return 0;
    if (ret == 0)
        ret = ld.ret;
    if (ret < 0)
        waypoints_free(list);
    list->skipped = ld.report.skipped;

    return ret;
}

int waypoints_save(struct waypoints *list)
{
    char line[WAYPOINTS_LINE_SIZE];
    struct fsFile *file;

    int ret = textFile_create(&file, WAYPOINTS_DIR, TMP_PATH);
    if (ret < 0)
        return ret;

    ret = textFile_put(file, HEADER "\n");
    for (size_t i = 0; (i < list->count) && (ret == 0); i++) {
        waypoints_formatLine(&list->point[i], line, sizeof(line));
        ret = textFile_put(file, line);
        if (ret == 0)
            ret = textFile_put(file, "\n");
    }

    return textFile_commitKeep(file, TMP_PATH, WAYPOINTS_FILE, ret,
                               &list->skipped);
}

static bool nameUsed(const struct waypoints *list, const char *name)
{
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->point[i].name, name) == 0)
            return true;
    }

    return false;
}

int waypoints_mark(const int32_t latitude, const int32_t longitude,
                   struct waypoint *point)
{
    struct waypoints list = { 0 };

    int ret = waypoints_load(&list);
    if (ret < 0)
        return ret;

    memset(point, 0, sizeof(*point));
    point->latitude = latitude;
    point->longitude = longitude;

    // One of count + 1 numbers is free
    unsigned int number = 1;
    do {
        snprintf(point->name, sizeof(point->name), "WP %u", number);
        number++;
    } while (nameUsed(&list, point->name));

    ret = waypoints_append(&list, point);
    if (ret == 0)
        ret = waypoints_save(&list);
    waypoints_free(&list);

    return ret;
}

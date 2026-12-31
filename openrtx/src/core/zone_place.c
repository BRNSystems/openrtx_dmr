/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/zone_place.h"
#include "core/config_file.h"
#include "core/csv.h"
#include "core/gps.h"
#include "core/text_file.h"
#include "core/utils.h"
#include "core/waypoints.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_SIZE 128U
#define TMP_FILE "/config/zone_places.tmp"
#define HEADER "zone,lat,lon,radius_km"
#define KM 1000U        ///< Metres.
#define MILLION 1000000 ///< Millionths of a degree.
#define DECIMAL 10
#define DECIMALS 3U     ///< Of a radius that count.
#define HYSTERESIS 10U  ///< The part an area is larger by, once inside.
#define NUMBER_SIZE 16U

enum zonePlaceField {
    FIELD_ZONE = 0,
    FIELD_LAT,
    FIELD_LON,
    FIELD_RADIUS,
    FIELDS, ///< Number of fields, not a field.
};

/**
 * What zonePlace_look() looks for, and the line read.
 */
struct look {
    const char *current;
    char *found;
    int32_t latitude;
    int32_t longitude;
    uint32_t radius; ///< Of the best so far, 0 for none.
    char line[LINE_SIZE];
};

/*
 * Kilometres with up to three decimals, as metres.
 */
static int parseRadius(const char *text, uint32_t *metres)
{
    char *end;
    uint32_t value;
    uint32_t unit = KM;

    if ((text[0] < '0') || (text[0] > '9'))
        return -EINVAL;

    const unsigned long km = strtoul(text, &end, DECIMAL);
    if (km > (ZONE_RADIUS_MAX / KM))
        return -EINVAL;

    value = (uint32_t)km * KM;
    if (*end == '.') {
        for (end++; (*end >= '0') && (*end <= '9'); end++) {
            unit /= DECIMAL;
            value += (uint32_t)(*end - '0') * unit;
        }
    }
    if ((*end != '\0') || (value < ZONE_RADIUS_MIN)
        || (value > ZONE_RADIUS_MAX))
        return -EINVAL;

    *metres = value;
    return 0;
}

int zonePlace_parseLine(char *line, struct zonePlace *place)
{
    char *field[FIELDS];

    if ((line[0] == '\0') || (line[0] == '#')
        || (strncmp(line, HEADER, sizeof(HEADER) - 1) == 0))
        return 1;
    if (csv_split(line, field, FIELDS) != FIELDS)
        return -EINVAL;

    const size_t len = strlen(field[FIELD_ZONE]);
    if ((len == 0) || (len >= ZONE_NAME_SIZE)
        || (waypoints_parseLatitude(field[FIELD_LAT], &place->latitude) < 0)
        || (waypoints_parseLongitude(field[FIELD_LON], &place->longitude) < 0)
        || (parseRadius(field[FIELD_RADIUS], &place->radius) < 0))
        return -EINVAL;

    memcpy(place->zone, field[FIELD_ZONE], len + 1);
    return 0;
}

static void listLine(void *ctx, char *line, uint16_t lineNo)
{
    struct zonePlaceList *list = ctx;
    struct zonePlace place;

    (void)lineNo;
    const int ret = (line == NULL) ? -EINVAL :
                                     zonePlace_parseLine(line, &place);
    if (ret > 0)
        return;

    if ((ret < 0) || (zonePlace_find(list, place.zone) != NULL)
        || (zonePlace_set(list, &place) < 0))
        list->skipped++;
}

int zonePlace_load(struct zonePlaceList *list)
{
    char *line = malloc(LINE_SIZE);

    memset(list, 0, sizeof(*list));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(ZONE_PLACE_FILE, line, LINE_SIZE, listLine,
                                  list);
    free(line);
    return (ret == -ENOENT) ? 0 : ret;
}

/*
 * Millionths of a degree as decimal degrees.
 */
static void formatDegrees(char *buf, const size_t size, const int32_t value)
{
    const uint32_t absolute = (uint32_t)labs((long)value);

    snprintf(buf, size, "%s%" PRIu32 ".%06" PRIu32, (value < 0) ? "-" : "",
             absolute / MILLION, absolute % MILLION);
}

static int savePlace(struct fsFile *file, const struct zonePlace *place)
{
    char line[LINE_SIZE] = "";
    char number[NUMBER_SIZE];

    // Each fits: only a name of quotes alone would take all of its room
    csv_append(line, sizeof(line) - 1U, place->zone);
    formatDegrees(number, sizeof(number), place->latitude);
    csv_append(line, sizeof(line) - 1U, number);
    formatDegrees(number, sizeof(number), place->longitude);
    csv_append(line, sizeof(line) - 1U, number);
    snprintf(number, sizeof(number), "%" PRIu32 ".%0*" PRIu32,
             place->radius / KM, (int)DECIMALS, place->radius % KM);
    csv_append(line, sizeof(line) - 1U, number);
    strcat(line, "\n");
    return textFile_put(file, line);
}

int zonePlace_save(struct zonePlaceList *list)
{
    struct fsFile *file;

    int ret = textFile_create(&file, CONFIG_DIR, TMP_FILE);
    if (ret < 0)
        return ret;

    ret = textFile_put(file, HEADER "\n");
    for (size_t i = 0; (i < list->count) && (ret == 0); i++)
        ret = savePlace(file, &list->place[i]);

    return textFile_commitKeep(file, TMP_FILE, ZONE_PLACE_FILE, ret,
                               &list->skipped);
}

struct zonePlace *zonePlace_find(struct zonePlaceList *list, const char *zone)
{
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->place[i].zone, zone) == 0)
            return &list->place[i];
    }

    return NULL;
}

int zonePlace_set(struct zonePlaceList *list, const struct zonePlace *place)
{
    struct zonePlace *old = zonePlace_find(list, place->zone);

    if (old == NULL) {
        if (list->count == ZONE_PLACES_MAX)
            return -ENOSPC;
        old = &list->place[list->count++];
    }

    *old = *place;
    return 0;
}

bool zonePlace_remove(struct zonePlaceList *list, const char *zone)
{
    struct zonePlace *place = zonePlace_find(list, zone);

    if (place == NULL)
        return false;

    list->count--;
    memmove(place, place + 1,
            (size_t)(&list->place[list->count] - place) * sizeof(*place));
    return true;
}

uint32_t zonePlace_nextRadius(const uint32_t radius, const bool larger)
{
    static const uint32_t series[] = { 500,   1000,  2000,   5000,  10000,
                                       20000, 50000, 100000, 200000 };

    if (larger) {
        for (size_t i = 0; i < ARRAY_SIZE(series); i++) {
            if (series[i] > radius)
                return series[i];
        }
    } else {
        for (size_t i = ARRAY_SIZE(series); i > 0; i--) {
            if (series[i - 1U] < radius)
                return series[i - 1U];
        }
    }

    return radius;
}

bool zonePlace_contains(const struct zonePlace *place, const int32_t latitude,
                        const int32_t longitude, const bool inside)
{
    const uint32_t extra = inside ? (place->radius / HYSTERESIS) : 0;

    return gps_distance(place->latitude, place->longitude, latitude, longitude)
        <= (place->radius + extra);
}

static void lookLine(void *ctx, char *line, uint16_t lineNo)
{
    struct look *look = ctx;
    struct zonePlace place;

    (void)lineNo;
    if ((line == NULL) || (zonePlace_parseLine(line, &place) != 0))
        return;

    if (((look->radius != 0) && (place.radius >= look->radius))
        || !zonePlace_contains(&place, look->latitude, look->longitude,
                               strcmp(place.zone, look->current) == 0))
        return;

    look->radius = place.radius;
    strcpy(look->found, place.zone);
}

int zonePlace_look(const int32_t latitude, const int32_t longitude,
                   const char *current, char *found)
{
    struct look *look = malloc(sizeof(*look));

    if (look == NULL)
        return -ENOMEM;

    look->current = current;
    look->found = found;
    look->latitude = latitude;
    look->longitude = longitude;
    look->radius = 0;
    const int ret = textFile_read(ZONE_PLACE_FILE, look->line,
                                  sizeof(look->line), lookLine, look);
    const bool inside = (look->radius != 0);
    free(look);
    if (ret < 0)
        return (ret == -ENOENT) ? 0 : ret;

    return inside ? 1 : 0;
}

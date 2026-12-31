/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ZONE_PLACE_H
#define ZONE_PLACE_H

#include "core/cps.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Zones with a place and a radius, docs/specs/zone-places.md. The functions
 * that read or write the file never run on the rtx thread.
 */

#define ZONE_PLACE_FILE "/config/zone_places.csv"
#define ZONE_PLACES_MAX 32U
#define ZONE_NAME_SIZE (CPS_STR_SIZE + 1U)
#define ZONE_RADIUS_DEFAULT 10000U ///< Metres.
#define ZONE_RADIUS_MIN 100U
#define ZONE_RADIUS_MAX 999000U

/**
 * The place of a zone.
 */
struct zonePlace {
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
    uint32_t radius;   ///< Metres.
    char zone[ZONE_NAME_SIZE];
};

/**
 * The places of the file.
 */
struct zonePlaceList {
    struct zonePlace place[ZONE_PLACES_MAX]; ///< The first count are valid.
    size_t count;
    uint16_t skipped;                        ///< Lines of the file refused.
};

/**
 * Take a line of the file.
 *
 * @param line: the line, changed.
 * @param place: filled.
 * @return 0, 1 for a comment, the line with the names or an empty one, or
 * -EINVAL.
 */
int zonePlace_parseLine(char *line, struct zonePlace *place);

/**
 * Read the file.
 *
 * @param list: filled with the places.
 * @return 0, also without a file, -ENOMEM or the file system's error.
 */
int zonePlace_load(struct zonePlaceList *list);

/**
 * Write the file.
 *
 * @param list: the places; skipped is cleared once the file with the refused
 * lines is kept as a backup.
 * @return 0, -ENODEV without a volume, or the file system's error.
 */
int zonePlace_save(struct zonePlaceList *list);

/**
 * @param list: the places.
 * @param zone: name of a zone.
 * @return its place, NULL if it has none.
 */
struct zonePlace *zonePlace_find(struct zonePlaceList *list, const char *zone);

/**
 * Give a zone a place, or another one.
 *
 * @param list: the places.
 * @param place: the place.
 * @return 0, or -ENOSPC.
 */
int zonePlace_set(struct zonePlaceList *list, const struct zonePlace *place);

/**
 * Take the place of a zone away.
 *
 * @param list: the places.
 * @param zone: name of the zone.
 * @return true if it had one.
 */
bool zonePlace_remove(struct zonePlaceList *list, const char *zone);

/**
 * The next radius of a fixed series.
 *
 * @param radius: metres.
 * @param larger: the next larger one, else smaller.
 * @return metres, the same at the ends.
 */
uint32_t zonePlace_nextRadius(const uint32_t radius, const bool larger);

/**
 * @param place: a place.
 * @param latitude: millionths of a degree.
 * @param longitude: millionths of a degree.
 * @param inside: the radio was in the area: it counts as a tenth larger.
 * @return true if the position is in the area.
 */
bool zonePlace_contains(const struct zonePlace *place, const int32_t latitude,
                        const int32_t longitude, const bool inside);

/**
 * Look in the file for the area of a position, the smallest of several.
 *
 * @param latitude: millionths of a degree.
 * @param longitude: millionths of a degree.
 * @param current: name of the zone whose area it was in, "" for none.
 * @param found: set to the name of the zone, ZONE_NAME_SIZE bytes.
 * @return 1 if there is one, 0 for none, also without a file, -ENOMEM or the
 * file system's error.
 */
int zonePlace_look(const int32_t latitude, const int32_t longitude,
                   const char *current, char *found);

#ifdef __cplusplus
}
#endif

#endif // ZONE_PLACE_H

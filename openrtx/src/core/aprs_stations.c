/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_stations.h"

#include <string.h>

void aprsStations_init(struct aprs_station_list *list)
{
    memset(list, 0, sizeof(*list));
}

static size_t findStation(const struct aprs_station_list *list,
                          const char *callsign)
{
    for (size_t i = 0; i < list->count; i++) {
        if (strncmp(list->stations[i].callsign, callsign,
                    APRS_STATION_CALL_SIZE)
            == 0)
            return i;
    }

    return list->count;
}

void aprsStations_update(struct aprs_station_list *list,
                         const struct aprs_station *heard)
{
    struct aprs_station entry = *heard;
    size_t index = findStation(list, heard->callsign);

    if (index < list->count) {
        const struct aprs_station *old = &list->stations[index];
        if (!entry.hasPosition) {
            entry.hasPosition = old->hasPosition;
            entry.latitude = old->latitude;
            entry.longitude = old->longitude;
        }
        if (entry.comment[0] == '\0')
            memcpy(entry.comment, old->comment, sizeof(entry.comment));
    } else if (list->count < APRS_STATIONS_MAX) {
        index = list->count;
        list->count++;
    } else {
        index = APRS_STATIONS_MAX - 1;
    }

    memmove(&list->stations[1], &list->stations[0],
            index * sizeof(struct aprs_station));
    list->stations[0] = entry;
}

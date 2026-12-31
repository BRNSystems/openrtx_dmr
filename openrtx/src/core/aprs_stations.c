/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_stations.h"

#include <pthread.h>
#include <string.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct aprs_station_list stations; ///< Written under the mutex.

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

void aprsStations_heard(const struct aprs_station *heard)
{
    pthread_mutex_lock(&mutex);
    aprsStations_update(&stations, heard);
    pthread_mutex_unlock(&mutex);
}

const struct aprs_station_list *aprsStations_list(void)
{
    return &stations;
}

bool aprsStations_get(const size_t index, struct aprs_station *station)
{
    pthread_mutex_lock(&mutex);
    const bool found = index < stations.count;
    if (found)
        *station = stations.stations[index];
    pthread_mutex_unlock(&mutex);

    return found;
}

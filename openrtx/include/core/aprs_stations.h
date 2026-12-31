/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_STATIONS_H
#define APRS_STATIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APRS_STATIONS_MAX 12U         ///< Stations kept, oldest replaced.
#define APRS_STATION_CALL_SIZE 10U    ///< "CALLSN-15" and its NUL.
#define APRS_STATION_COMMENT_SIZE 32U ///< Comment kept, with its NUL.

/** One heard APRS station. */
struct aprs_station {
    int32_t latitude;                        ///< Microdegrees, north positive.
    int32_t longitude;                       ///< Microdegrees, east positive.
    uint32_t heard;                          ///< Tick when last heard, ms.
    char callsign[APRS_STATION_CALL_SIZE];   ///< Source callsign and SSID.
    char comment[APRS_STATION_COMMENT_SIZE]; ///< Last comment or status.
    bool hasPosition;                        ///< latitude/longitude valid.
};

/** The heard stations, newest first. */
struct aprs_station_list {
    struct aprs_station stations[APRS_STATIONS_MAX]; ///< Newest first.
    size_t count;                                    ///< Entries used.
};

/**
 * Empty a station list.
 *
 * @param list: the list.
 */
void aprsStations_init(struct aprs_station_list *list);

/**
 * Record a heard station, moving it to the top of the list. A station
 * already in the list keeps its position or comment when the new report has
 * none; a new station replaces the oldest one when the list is full.
 *
 * @param list: the list.
 * @param heard: the station heard; its callsign identifies it.
 */
void aprsStations_update(struct aprs_station_list *list,
                         const struct aprs_station *heard);

/*
 * The stations this radio heard. Only the UI thread adds to them.
 */

/**
 * UI thread: put a station in the list of the radio.
 *
 * @param heard: the station.
 */
void aprsStations_heard(const struct aprs_station *heard);

/**
 * UI thread: the list of the radio.
 *
 * @return the list.
 */
const struct aprs_station_list *aprsStations_list(void);

/**
 * Any thread: a station of the list of the radio.
 *
 * @param index: 0 for the one heard last.
 * @param station: filled.
 * @return false past the last one.
 */
bool aprsStations_get(const size_t index, struct aprs_station *station);

#ifdef __cplusplus
}
#endif

#endif // APRS_STATIONS_H

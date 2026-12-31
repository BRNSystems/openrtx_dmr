/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAT_PASS_H
#define SAT_PASS_H

#include "core/sgp4.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Satellites as seen from a place, and their next passes,
 * docs/specs/satellites.md. Times are UTC seconds since 2000-01-01, see
 * datetime_toSeconds().
 */

/**
 * A place on the Earth, for the look angles.
 */
struct satObserver {
    float position[3]; ///< Fixed to the Earth, km.
    float sinLat;
    float cosLat;
    float sinLon;
    float cosLon;
};

/**
 * A satellite with its model ready.
 */
struct satellite {
    struct sgp4 orbit;
    double epoch; ///< Days since 2000-01-01.
};

/**
 * Where a satellite is seen.
 */
struct satLook {
    float azimuth;   ///< Degrees from true north, 0 to below 360.
    float elevation; ///< Degrees above the horizon, negative below.
    float range;     ///< km.
    float rate;      ///< Change of the range, km/s; negative: it comes.
};

/**
 * A pass over the horizon.
 */
struct satPass {
    uint32_t start;    ///< Rises.
    uint32_t peak;     ///< Is highest.
    uint32_t end;      ///< Sets.
    uint16_t startAz;  ///< Direction where it rises, degrees.
    uint16_t peakAz;   ///< Direction at the highest point.
    uint16_t endAz;    ///< Direction where it sets.
    uint8_t elevation; ///< Highest elevation, degrees.
    uint8_t satellite; ///< For the caller: which one.
};

/**
 * A search for passes, done in small steps.
 */
struct satSearch {
    const struct satellite *sat;
    const struct satObserver *observer;
    uint32_t time;   ///< Looked at last.
    uint32_t until;  ///< No pass that rises later is wanted.
    uint32_t rise;   ///< Start of the pass in progress, 0 for none.
    float elevation; ///< At that time, degrees.
};

/**
 * What a step of a search found.
 */
enum satSearchResult {
    SAT_SEARCH_MORE = 0, ///< Nothing yet.
    SAT_SEARCH_PASS,     ///< A pass; the search may go on.
    SAT_SEARCH_END,      ///< There are no more.
};

/**
 * Prepare a place.
 *
 * @param observer: filled for the other functions.
 * @param latitude: millionths of a degree, north positive.
 * @param longitude: millionths of a degree, east positive.
 * @param altitude: metres.
 */
void satPass_observer(struct satObserver *observer, const int32_t latitude,
                      const int32_t longitude, const int16_t altitude);

/**
 * Prepare a satellite.
 *
 * @param sat: filled for the other functions.
 * @param tle: its elements.
 * @return 0, or the error of sgp4_init().
 */
int satPass_prepare(struct satellite *sat, const struct tle *tle);

/**
 * Where a satellite is seen at a time.
 *
 * @param sat: the satellite.
 * @param observer: the place.
 * @param time: the time.
 * @param look: the result.
 * @return 0, or the error of sgp4_propagate().
 */
int satPass_look(const struct satellite *sat,
                 const struct satObserver *observer, const uint32_t time,
                 struct satLook *look);

/**
 * Begin a search. A satellite in sight at that time counts from its rise.
 *
 * @param search: filled; it keeps the pointers.
 * @param sat: the satellite.
 * @param observer: the place.
 * @param from: when to begin.
 * @param until: when to stop.
 */
void satSearch_begin(struct satSearch *search, const struct satellite *sat,
                     const struct satObserver *observer, const uint32_t from,
                     const uint32_t until);

/**
 * Go on with a search, for the time of some dozens of positions at most.
 *
 * @param search: the search.
 * @param pass: filled with a pass found.
 * @return enum satSearchResult.
 */
uint8_t satSearch_step(struct satSearch *search, struct satPass *pass);

/**
 * How far a frequency is shifted by the movement of the satellite.
 *
 * @param frequency: Hz, as sent.
 * @param rate: struct satLook, rate.
 * @return Hz to add to it to receive it; to transmit, subtract the shift.
 */
int32_t satPass_doppler(const uint32_t frequency, const float rate);

#ifdef __cplusplus
}
#endif

#endif // SAT_PASS_H

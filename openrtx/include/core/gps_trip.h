/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPS_TRIP_H
#define GPS_TRIP_H

#include <stdint.h>
#include "core/gps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Trip computer: what was travelled since power-on or the last reset. It
 * counts whenever the GPS has a position; the way made without one is not
 * counted, nor is its time.
 */

#define GPS_TRIP_STEP_M 25U   ///< Shortest way counted, over the GPS's noise.
#define GPS_TRIP_CLIMB_M 10   ///< Smallest change of altitude counted.
#define GPS_TRIP_MOVING_KMH 1 ///< Slower is standing.

/**
 * Figures of a trip.
 */
struct gpsTrip {
    uint32_t distance; ///< Metres travelled.
    uint32_t moving;   ///< Seconds on the move.
    uint32_t climb;    ///< Metres gone up.
    uint32_t descent;  ///< Metres gone down.
    uint16_t topSpeed; ///< km/h.
};

/**
 * Take the data of a GPS sentence into account.
 *
 * @param gps: the GPS data.
 */
void gpsTrip_update(const gps_t *gps);

/**
 * @param trip: filled with the figures so far.
 */
void gpsTrip_get(struct gpsTrip *trip);

/**
 * Start again from zero.
 */
void gpsTrip_reset(void);

/**
 * Average speed on the move.
 *
 * @param trip: the figures.
 * @return tenths of km/h, 0 before any movement.
 */
uint32_t gpsTrip_average(const struct gpsTrip *trip);

#ifdef __cplusplus
}
#endif

#endif // GPS_TRIP_H

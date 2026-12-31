/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SUN_H
#define SUN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Elevation of the centre of the sun, degrees, when its upper edge is seen
/// on the horizon: 34' of refraction and 16' of radius.
#define SUN_HORIZON (-0.8333f)
#define SUN_TWILIGHT (-6.0f) ///< The end of civil twilight.

/**
 * What the sun does on a day.
 */
enum sunState {
    SUN_RISES = 0,  ///< It rises and sets.
    SUN_STAYS_UP,   ///< It is above the elevation all day.
    SUN_STAYS_DOWN, ///< It is below the elevation all day.
};

/**
 * A day, times in UTC seconds since 2000.
 */
struct sunDay {
    uint32_t rise; ///< Only if state is SUN_RISES.
    uint32_t noon; ///< The sun is in the south, or the north.
    uint32_t set;  ///< Only if state is SUN_RISES.
    uint8_t state; ///< enum sunState.
};

/**
 * Where the sun is: Meeus, Astronomical Algorithms, chapters 25 (low
 * accuracy, 0.01 degrees) and 28.
 *
 * @param days: since 2000-01-01 12:00.
 * @param declination: set to radians.
 * @param equation: set to the equation of time, radians: apparent less mean.
 */
void sun_position(const double days, float *declination, float *equation);

/**
 * When the sun passes an elevation, to about a minute.
 *
 * @param day: the noon of the sun nearest to this time is taken.
 * @param latitude: millionths of a degree.
 * @param longitude: millionths of a degree.
 * @param elevation: degrees, SUN_HORIZON for rise and set.
 * @param result: the times.
 */
void sun_day(const uint32_t day, const int32_t latitude,
             const int32_t longitude, const float elevation,
             struct sunDay *result);

#ifdef __cplusplus
}
#endif

#endif // SUN_H

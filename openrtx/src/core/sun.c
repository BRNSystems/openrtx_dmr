/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sun.h"
#include <math.h>

#define DEG_RAD 0.01745329f
#define MICRODEG_RAD (DEG_RAD * 1e-6f)
#define PI_F 3.14159265f
#define SECONDS_PER_DAY 86400.0
#define SECONDS_PER_RAD 13750.99f ///< The Earth turns once in a day.
#define SECONDS_PER_DEG 240.0f
#define J2000_SECONDS 43200.0     ///< 2000-01-01 12:00.
#define DAYS_PER_CENTURY 36525.0f
#define TURN 360.0
#define ROUNDS 3 ///< The sun moves a little until it rises or sets.

/*
 * An angle that grows with the time, within one turn, in radians. In double
 * as single precision loses the fraction.
 */
static float angle(const double start, const double rate, const double days)
{
    return (float)fmod(start + (rate * days), TURN) * DEG_RAD;
}

void sun_position(const double days, float *declination, float *equation)
{
    const float t = (float)days / DAYS_PER_CENTURY;

    // Rates a day: those of the book for a century / 36525
    const float mean = angle(280.46646, 0.98564736, days);
    const float anomaly = angle(357.52911, 0.98560028, days);
    const float node = angle(125.04, -0.05295374, days);

    // Equation of the centre, then the apparent longitude
    const float centre = ((1.914602f - (0.004817f * t)) * sinf(anomaly))
                       + ((0.019993f - (0.000101f * t)) * sinf(2.0f * anomaly))
                       + (0.000289f * sinf(3.0f * anomaly));
    const float lon = mean
                    + ((centre - 0.00569f - (0.00478f * sinf(node))) * DEG_RAD);
    const float tilt = (23.439291f - (0.0130042f * t) + (0.00256f * cosf(node)))
                     * DEG_RAD;

    *declination = asinf(sinf(tilt) * sinf(lon));

    // Mean longitude less right ascension, near zero (28.1)
    const float ascension = atan2f(cosf(tilt) * sinf(lon), cosf(lon));
    const float diff = mean - (0.0057183f * DEG_RAD) - ascension;
    *equation = remainderf(diff, 2.0f * PI_F);
}

static double daysOf(const double seconds)
{
    return (seconds - J2000_SECONDS) / SECONDS_PER_DAY;
}

void sun_day(const uint32_t day, const int32_t latitude,
             const int32_t longitude, const float elevation,
             struct sunDay *result)
{
    const float sinLat = sinf((float)latitude * MICRODEG_RAD);
    const float cosLat = cosf((float)latitude * MICRODEG_RAD);
    const float sinElevation = sinf(elevation * DEG_RAD);
    // Noon of the mean sun at the place, on the day nearest to the time
    const double shift = J2000_SECONDS
                       - ((double)longitude * 1e-6 * (double)SECONDS_PER_DEG);
    const double noon =
        (round((day - shift) / SECONDS_PER_DAY) * SECONDS_PER_DAY) + shift;
    float declination;
    float equation;

    sun_position(daysOf(noon), &declination, &equation);
    result->noon = (uint32_t)(noon - (double)(equation * SECONDS_PER_RAD));
    result->state = SUN_RISES;

    for (int side = -1; side <= 1; side += 2) {
        double time = result->noon;
        for (int i = 0; i < ROUNDS; i++) {
            sun_position(daysOf(time), &declination, &equation);
            const float cosHour = (sinElevation - (sinLat * sinf(declination)))
                                / (cosLat * cosf(declination));
            if (cosHour >= 1.0f) {
                result->state = SUN_STAYS_DOWN;
                break;
            }
            if (cosHour <= -1.0f) {
                result->state = SUN_STAYS_UP;
                break;
            }
            time = noon
                 + (double)(((float)side * acosf(cosHour)) - equation)
                       * (double)SECONDS_PER_RAD;
        }

        if (side < 0)
            result->rise = (uint32_t)time;
        else
            result->set = (uint32_t)time;
    }
}

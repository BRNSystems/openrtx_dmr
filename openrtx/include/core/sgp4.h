/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SGP4_H
#define SGP4_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Orbit of a satellite from its two-line elements, by the SGP4 model of
 * Spacetrack Report No. 3 (Hoots and Roehrich, 1980), section 6, with its
 * WGS72 constants. Only orbits below 225 minutes: the deep space model SDP4
 * is not here. See docs/specs/satellites.md.
 */

#define TLE_NAME_SIZE 17  ///< Name of a satellite, with NUL.
#define TLE_LINE_CHARS 69 ///< Characters of an element line.

/**
 * Elements of a satellite, in the units of the model.
 */
struct tle {
    double epoch;             ///< Days since 2000-01-01 00:00 UTC.
    double bstar;             ///< Drag term, per Earth radius.
    double inclination;       ///< Radians.
    double node;              ///< Right ascension of the node, radians.
    double eccentricity;      ///< 0 to below 1.
    double perigee;           ///< Argument of perigee, radians.
    double anomaly;           ///< Mean anomaly, radians.
    double motion;            ///< Mean motion, radians per minute.
    uint32_t number;          ///< Catalogue number, 0 if not a number.
    char name[TLE_NAME_SIZE]; ///< From the title line, else the number.
};

/**
 * What the model works out once for a satellite. The angles that grow with
 * the time are kept in double precision, single would lose a kilometre in
 * two weeks.
 */
struct sgp4 {
    double anomaly;     ///< Mean anomaly at epoch, radians.
    double perigee;     ///< Argument of perigee at epoch.
    double node;        ///< Right ascension of the node at epoch.
    double anomalyRate; ///< Secular rates, radians per minute.
    double perigeeRate;
    double nodeRate;
    double nodeDrag;    ///< Of the square of the time.
    double lonDrag[4];  ///< Mean longitude, of the time to the 2nd to 5th.
    double axisDrag[4]; ///< Semimajor axis, of the time to the 1st to 4th.
    double eccDrag;     ///< Eccentricity lost per minute, B* C4.
    float eccentricity;
    float inclination;
    float cosIncl;
    float sinIncl;
    float motion;       ///< Mean motion recovered, radians per minute.
    float axis;         ///< Semimajor axis, Earth radii.
    float eta;
    float eccWave;      ///< B* C5.
    float sinAnomaly;   ///< Of the anomaly at epoch.
    float perigeeDrag;  ///< Delta omega per minute.
    float anomalyDrag;  ///< Factor of delta M.
    float anomalyStart; ///< (1 + eta cos M0)^3.
};

/**
 * Position and velocity, true equator and mean equinox of date.
 */
struct sgp4State {
    float position[3]; ///< km.
    float velocity[3]; ///< km/s.
};

/**
 * Read the two element lines. The checksums must match.
 *
 * @param line1: line 1, TLE_LINE_CHARS characters or more.
 * @param line2: line 2, as line 1.
 * @param tle: filled with the elements; its name is the catalogue number.
 * @return 0, -EINVAL for lines that are not a pair of element lines.
 */
int tle_parse(const char *line1, const char *line2, struct tle *tle);

/**
 * Set the name of a satellite from the title line above its elements.
 *
 * @param tle: the satellite.
 * @param title: the line, with or without a leading "0 ".
 */
void tle_setName(struct tle *tle, const char *title);

/**
 * Prepare the model for a satellite.
 *
 * @param orbit: filled for sgp4_propagate().
 * @param tle: its elements.
 * @return 0, -ENOTSUP for a period of 225 minutes or more, -EDOM for
 * elements that are not an orbit around the Earth.
 */
int sgp4_init(struct sgp4 *orbit, const struct tle *tle);

/**
 * Position and velocity at a time.
 *
 * @param orbit: from sgp4_init().
 * @param minutes: since the epoch of the elements, may be negative.
 * @param out: the result.
 * @return 0, -EDOM if the satellite has decayed by then.
 */
int sgp4_propagate(const struct sgp4 *orbit, const double minutes,
                   struct sgp4State *out);

#ifdef __cplusplus
}
#endif

#endif // SGP4_H

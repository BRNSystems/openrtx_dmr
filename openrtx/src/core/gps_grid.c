/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * UTM and MGRS from WGS84 positions.
 *
 * The projection is the Krueger series of the transverse Mercator to the
 * third order in n, as given in C. F. F. Karney, "Transverse Mercator with
 * an accuracy of a few nanometers", J. Geodesy 85 (2011), eqs. (7), (8),
 * (11) and (35), https://arxiv.org/abs/1002.1417, and in NGA.SIG.0012
 * 2.0.0 "The Universal Grids and the Transverse Mercator and Polar
 * Stereographic Map Projections" (2014), section 2,
 * https://earth-info.nga.mil/php/download.php?file=coord-utmups.
 * Zones, bands and the 100 km square letters follow DMA TM 8358.1
 * "Datums, Ellipsoids, Grids and Grid Reference Systems" (1990),
 * sections 2 and 3, https://earth-info.nga.mil/php/download.php?file=coord-grids.
 */

#include "core/gps.h"
#include "core/utils.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>

#define MICRODEG 1000000
#define MICRODEG_RAD (3.14159265f / 180000000.0f)
#define WGS84_A 6378137.0f         // Semi-major axis, m
#define WGS84_INV_F 298.257223563f // Inverse flattening
#define UTM_K0 0.9996f             // Central scale factor
#define UTM_E0 500000.0f           // False easting, m
#define UTM_N0_SOUTH 10000000.0f   // False northing south, m
#define UTM_LAT_MIN (-80 * MICRODEG)
#define UTM_LAT_MAX (84 * MICRODEG)
#define UTM_ZONE_WIDTH (6 * MICRODEG)
#define BAND_HEIGHT (8 * MICRODEG)
#define MGRS_SQUARE 100000 // 100 km square side, m

static const char bandLetters[] = "CDEFGHJKLMNPQRSTUVWX";

/*
 * Column letters repeat every three zones, row letters (20, I and O left
 * out) restart every 2000 km; even zones start the rows at F.
 */
static const char columnLetters[] = "ABCDEFGHJKLMNPQRSTUVWXYZ";
static const char rowLetters[] = "ABCDEFGHJKLMNPQRSTUV";

#define MGRS_COLUMNS_PER_SET 8
#define MGRS_ROW_SHIFT_EVEN 5

void gps_toDms(const int32_t microdeg, struct dmsCoord *dms)
{
    const uint32_t value = (uint32_t)labs(microdeg);
    const uint32_t tenths =
        (uint32_t)(((uint64_t)(value % MICRODEG) * 36000) / MICRODEG);

    dms->negative = microdeg < 0;
    dms->degrees = value / MICRODEG;
    dms->minutes = tenths / 600;
    dms->tenths = tenths % 600;
}

/*
 * Zone of a position, DMA TM 8358.1 section 2-6: zone 32 is widened over
 * southern Norway and zones 31 to 37 are reshaped over Svalbard.
 */
static uint8_t utmZone(const int32_t lat, const int32_t lon)
{
    int32_t zone = ((lon + (180 * MICRODEG)) / UTM_ZONE_WIDTH) + 1;

    if (zone > 60)
        zone = 1;

    if ((lat >= 56 * MICRODEG) && (lat < 64 * MICRODEG) && (lon >= 3 * MICRODEG)
        && (lon < 12 * MICRODEG))
        return 32;

    if ((lat >= 72 * MICRODEG) && (lon >= 0) && (lon < 42 * MICRODEG)) {
        if (lon < 9 * MICRODEG)
            return 31;
        if (lon < 21 * MICRODEG)
            return 33;
        if (lon < 33 * MICRODEG)
            return 35;
        return 37;
    }

    return (uint8_t)zone;
}

int gps_toUtm(const int32_t lat, const int32_t lon, struct utmCoord *utm)
{
    if ((lat < UTM_LAT_MIN) || (lat > UTM_LAT_MAX))
        return -ERANGE;

    const uint8_t zone = utmZone(lat, lon);
    const int32_t lon0 = ((int32_t)zone * UTM_ZONE_WIDTH) - (183 * MICRODEG);
    int32_t band = (lat - UTM_LAT_MIN) / BAND_HEIGHT;

    // Band X spans 12 degrees, up to 84N.
    if (band > 19)
        band = 19;

    // Karney (2011), eq. (2) and (35).
    const float f = 1.0f / WGS84_INV_F;
    const float n = f / (2.0f - f);
    const float n2 = n * n;
    const float n3 = n2 * n;
    const float e = 2.0f * sqrtf(n) / (1.0f + n);
    const float bigA = WGS84_A / (1.0f + n) * (1.0f + (n2 / 4.0f));
    const float alpha[3] = {
        (n / 2.0f) - (2.0f * n2 / 3.0f) + (5.0f * n3 / 16.0f),
        (13.0f * n2 / 48.0f) - (3.0f * n3 / 5.0f),
        61.0f * n3 / 240.0f,
    };

    const float phi = lat * MICRODEG_RAD;
    const float lambda = (lon - lon0) * MICRODEG_RAD;
    const float sinPhi = sinf(phi);

    // Conformal latitude, eqs. (7) and (8).
    const float t = sinhf(atanhf(sinPhi) - (e * atanhf(e * sinPhi)));

    // Spherical transverse Mercator, eq. (11).
    const float xiP = atan2f(t, cosf(lambda));
    const float etaP = atanhf(sinf(lambda) / sqrtf(1.0f + (t * t)));

    // Krueger series, eq. (35) applied through eq. (11).
    float xi = xiP;
    float eta = etaP;

    for (size_t j = 0; j < ARRAY_SIZE(alpha); j++) {
        const float a = alpha[j];
        const float k = 2.0f * (float)(j + 1);

        xi += a * sinf(k * xiP) * coshf(k * etaP);
        eta += a * cosf(k * xiP) * sinhf(k * etaP);
    }

    float northing = UTM_K0 * bigA * xi;

    if (lat < 0)
        northing += UTM_N0_SOUTH;

    utm->easting = (uint32_t)floorf(UTM_E0 + (UTM_K0 * bigA * eta));
    utm->northing = (uint32_t)floorf(northing);
    utm->zone = zone;
    utm->band = bandLetters[band];

    return 0;
}

void gps_mgrsSquare(const struct utmCoord *utm, char letters[3])
{
    const uint8_t set = (utm->zone - 1) % 3;
    const uint32_t column = (utm->easting / MGRS_SQUARE) - 1;
    uint32_t row = utm->northing / MGRS_SQUARE;

    if ((utm->zone % 2) == 0)
        row += MGRS_ROW_SHIFT_EVEN;

    letters[0] = columnLetters[(set * MGRS_COLUMNS_PER_SET) + column];
    letters[1] = rowLetters[row % (sizeof(rowLetters) - 1)];
    letters[2] = '\0';
}

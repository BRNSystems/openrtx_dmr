/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ETSI TS 102 361-2 V2.4.1, table 7.3: 4 reserved bits, position error (3),
 * longitude (25), latitude (24). 7.2.16 and 7.2.17: two's complement, in
 * steps of 360/2^25 and 180/2^24 degrees, which are the same.
 * https://www.etsi.org/deliver/etsi_ts/102300_102399/10236102/
 */

#include "protocols/data/dmr_gps_info.h"
#include <string.h>

#define FLCO_MASK 0x3F
#define FLCO_GPS_INFO 0x08
#define FID_ETSI 0x00
#define ERROR_SHIFT 1
#define ERROR_UNKNOWN 7 ///< 7.2.15: also "no valid location data".
#define STEP_SHIFT 25   ///< Steps in 360 degrees, as a power of two.
#define CIRCLE 360000000LL
#define LATITUDE_STEPS_MAX 0x7FFFFF

static uint32_t read24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static void write24(uint8_t *p, const uint32_t value)
{
    p[0] = (value >> 16) & 0xFF;
    p[1] = (value >> 8) & 0xFF;
    p[2] = value & 0xFF;
}

/*
 * Divide, rounding to the nearest.
 */
static int32_t divide(const int64_t value, const int64_t by)
{
    return (int32_t)((value + ((value < 0) ? -(by / 2) : (by / 2))) / by);
}

static int32_t toMicrodegrees(const int32_t steps)
{
    return divide(steps * CIRCLE, 1LL << STEP_SHIFT);
}

static int32_t toSteps(const int32_t microdegrees)
{
    return divide((int64_t)microdegrees * (1LL << STEP_SHIFT), CIRCLE);
}

bool dmrGpsInfo_decode(const uint8_t *lc, struct dmrGpsInfo *info)
{
    if (((lc[0] & FLCO_MASK) != FLCO_GPS_INFO) || (lc[1] != FID_ETSI))
        return false;

    int32_t lon = (int32_t)(((uint32_t)(lc[2] & 1) << 24) | read24(lc + 3));
    int32_t lat = (int32_t)read24(lc + 6);

    if (lon & 0x1000000)
        lon -= 0x2000000;
    if (lat & 0x800000)
        lat -= 0x1000000;

    // Radios without a fix send zeros
    if ((lat == 0) && (lon == 0))
        return false;

    info->latitude = toMicrodegrees(lat);
    info->longitude = toMicrodegrees(lon);
    return true;
}

void dmrGpsInfo_encode(const struct dmrGpsInfo *info, uint8_t *lc)
{
    const uint32_t lon = (uint32_t)toSteps(info->longitude);
    int32_t lat = toSteps(info->latitude);

    // The north pole itself has no value
    if (lat > LATITUDE_STEPS_MAX)
        lat = LATITUDE_STEPS_MAX;

    memset(lc, 0x00, DMR_GPS_INFO_LC_BYTES);
    lc[0] = FLCO_GPS_INFO;
    lc[1] = FID_ETSI;
    lc[2] = (ERROR_UNKNOWN << ERROR_SHIFT) | ((lon >> 24) & 1);
    write24(lc + 3, lon);
    write24(lc + 6, (uint32_t)lat);
}

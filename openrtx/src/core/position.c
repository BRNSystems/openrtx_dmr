/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/position.h"
#include <string.h>

uint8_t position_get(struct position *pos, const gps_t *gps,
                     const settings_t *settings)
{
    memset(pos, 0, sizeof(*pos));
    if (gps_hasPosition(gps)) {
        pos->latitude = gps->latitude;
        pos->longitude = gps->longitude;
        pos->altitude = gps->altitude;
        pos->source = POSITION_GPS;
    } else if (settings->gpsFixed
               && ((settings->gpsFixedLat != 0)
                   || (settings->gpsFixedLon != 0))) {
        pos->latitude = settings->gpsFixedLat;
        pos->longitude = settings->gpsFixedLon;
        pos->source = POSITION_FIXED;
    }

    return pos->source;
}

uint8_t position_toSend(struct position *pos, const gps_t *gps,
                        const settings_t *settings)
{
    const uint8_t source = position_get(pos, gps, settings);

    if ((source != POSITION_FIXED) || settings->gpsFixedSend)
        return source;

    memset(pos, 0, sizeof(*pos));
    return POSITION_NONE;
}

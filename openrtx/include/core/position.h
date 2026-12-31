/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POSITION_H
#define POSITION_H

#include "core/gps.h"
#include "core/settings.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Where a position comes from.
 */
enum positionSource {
    POSITION_NONE = 0, ///< There is none.
    POSITION_GPS,      ///< The GPS has a fix.
    POSITION_FIXED,    ///< Typed or taken before, setting gps_fixed.
};

/**
 * A position on the Earth.
 */
struct position {
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
    int16_t altitude;  ///< Metres above the sea.
    uint8_t source;    ///< enum positionSource.
};

/**
 * Where the radio is, for the screens that need a position. What is
 * transmitted uses position_toSend().
 *
 * @param pos: filled with the position, zeros without one.
 * @param gps: the state of the GPS.
 * @param settings: the settings.
 * @return its source, enum positionSource.
 */
uint8_t position_get(struct position *pos, const gps_t *gps,
                     const settings_t *settings);

/**
 * The position to transmit: that of the GPS, or the fixed one only if the
 * setting gps_fixed_send allows it too.
 *
 * @param pos: filled with the position, zeros without one.
 * @param gps: the state of the GPS.
 * @param settings: the settings.
 * @return its source, enum positionSource.
 */
uint8_t position_toSend(struct position *pos, const gps_t *gps,
                        const settings_t *settings);

#ifdef __cplusplus
}
#endif

#endif // POSITION_H

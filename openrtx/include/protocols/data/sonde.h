/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SONDE_H
#define SONDE_H

#include <stdint.h>

#define SONDE_SERIAL_LENGTH 8U ///< Characters of a serial number.

/**
 * Makes of radiosondes, docs/specs/radiosonde.md.
 */
enum sondeMake {
    SONDE_RS41 = 0, ///< Vaisala RS41.
    SONDE_DFM,      ///< Graw DFM-06, DFM-09, DFM-17 and PS-15.
};

/**
 * What a radiosonde says of itself.
 */
struct sondeData {
    int32_t latitude;        ///< Microdegrees, north positive.
    int32_t longitude;       ///< Microdegrees, east positive.
    int32_t altitude;        ///< Metres above the WGS 84 ellipsoid.
    int16_t climb;           ///< Vertical speed, cm/s, up positive.
    uint16_t speed;          ///< Speed over ground, cm/s.
    uint16_t heading;        ///< Direction of it, degrees from north.
    uint16_t number;         ///< Frame number, one a second.
    uint8_t satellites;      ///< Satellites of the position.
    uint8_t battery;         ///< Battery, 0.1 V, 0 if not told.
    uint8_t hasPosition : 1, ///< Position, climb, speed, heading are valid.
        encrypted       : 1, ///< Military sonde: no position is sent.
        inFlight        : 1, ///< Launched.
        falling         : 1, ///< On its way down.
        make            : 2, ///< enum sondeMake.
        _unused         : 2;
    char serial[SONDE_SERIAL_LENGTH + 1U]; ///< Serial number.
};

#endif // SONDE_H

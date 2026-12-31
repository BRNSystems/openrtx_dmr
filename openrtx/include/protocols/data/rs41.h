/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RS41_H
#define RS41_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Frames of the RS41 radiosonde, docs/specs/radiosonde.md.
 */

#define RS41_HEADER_BYTES 8U    ///< Known bytes at the start of a frame.
#define RS41_TYPE_OFFSET 56U    ///< Byte which tells the length.
#define RS41_FRAME_BYTES 320U   ///< Frame of the usual length.
#define RS41_LONG_BYTES 518U    ///< Frame with data of other instruments.
#define RS41_SERIAL_LENGTH 8U   ///< Characters of a serial number.
#define RS41_PARITY_OFFSET 8U   ///< Parity of the first code word.
#define RS41_PARITY_BYTES 24U   ///< Parity of each of the two code words.
#define RS41_BLOCKS_OFFSET 57U  ///< First block.
#define RS41_BLOCK_STATUS 0x79U ///< Block with the serial number.
#define RS41_BLOCK_GPSPOS 0x7BU ///< Block with the position.

/// First bytes of a frame, as sent.
extern const uint8_t rs41_header[RS41_HEADER_BYTES];

/**
 * What one frame says.
 */
struct rs41_data {
    int32_t latitude;        ///< Microdegrees, north positive.
    int32_t longitude;       ///< Microdegrees, east positive.
    int32_t altitude;        ///< Metres above the WGS 84 ellipsoid.
    int16_t climb;           ///< Vertical speed, cm/s, up positive.
    uint16_t speed;          ///< Speed over ground, cm/s.
    uint16_t heading;        ///< Direction of it, degrees from north.
    uint16_t number;         ///< Frame number, one a second.
    uint8_t satellites;      ///< Satellites of the position.
    uint8_t battery;         ///< Battery, 0.1 V.
    uint8_t hasPosition : 1, ///< Position, climb, speed, heading are valid.
        encrypted       : 1, ///< Military sonde: no position is sent.
        inFlight        : 1, ///< Launched.
        falling         : 1, ///< On its way down.
        _unused         : 4;
    char serial[RS41_SERIAL_LENGTH + 1U]; ///< Serial number.
};

/**
 * Apply or remove the mask of a frame.
 *
 * @param frame: frame, changed in place.
 * @param length: bytes in it.
 */
void rs41_mask(uint8_t *frame, const size_t length);

/**
 * Length of a frame.
 *
 * @param type: byte RS41_TYPE_OFFSET as received, with the mask.
 * @return RS41_FRAME_BYTES or RS41_LONG_BYTES, the more likely one.
 */
size_t rs41_frameLength(const uint8_t type);

/**
 * Read a frame.
 *
 * @param frame: frame as received, with the mask; overwritten.
 * @param length: bytes in it, as rs41_frameLength() told.
 * @param data: filled with what it says.
 * @return 0, -EINVAL for a wrong length, -EBADMSG if not even the serial
 * number could be read.
 */
int rs41_decode(uint8_t *frame, const size_t length, struct rs41_data *data);

/**
 * Convert a position and velocity from the axes of the earth.
 *
 * @param ecef: X, Y, Z in cm.
 * @param velocity: along the same axes, cm/s.
 * @param data: position, climb, speed and heading are set, hasPosition too.
 * @return false, and hasPosition clear, for a place not near the ground.
 */
bool rs41_setPosition(const int32_t ecef[3], const int16_t velocity[3],
                      struct rs41_data *data);

#ifdef __cplusplus
}
#endif

#endif // RS41_H

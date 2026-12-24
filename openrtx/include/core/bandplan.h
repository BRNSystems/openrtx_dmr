/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BANDPLAN_H
#define BANDPLAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Repeater shifts of the amateur band plans, docs/specs/repeater-shift.md.
 * Frequencies in Hz.
 */

/**
 * IARU regions, settings_t bandplan_region.
 */
enum bandplanRegion {
    BANDPLAN_REGION_1 = 0, ///< Europe, Africa, Middle East.
    BANDPLAN_REGION_2,     ///< The Americas.
    BANDPLAN_REGION_3,     ///< Asia, Pacific.
    BANDPLAN_REGIONS,      ///< Number of regions.
};

/**
 * Direction of the TX frequency from the RX one.
 */
enum shiftDirection {
    SHIFT_SIMPLEX = 0, ///< TX on the RX frequency.
    SHIFT_PLUS,        ///< TX above.
    SHIFT_MINUS,       ///< TX below.
    SHIFT_DIRECTIONS,  ///< Number of directions.
};

/**
 * @param rx: RX frequency, a repeater's output.
 * @param region: enum bandplanRegion.
 * @return the shift of the repeater sub-band holding rx (TX = RX + shift),
 * 0 outside them or for an unknown region.
 */
int32_t bandplan_shift(const uint32_t rx, const uint8_t region);

/**
 * @param rx: RX frequency.
 * @param region: enum bandplanRegion.
 * @return the usual repeater offset of the band holding rx, 0 outside the
 * 2 m and 70 cm bands.
 */
uint32_t bandplan_offset(const uint32_t rx, const uint8_t region);

/**
 * @return enum shiftDirection of a channel.
 */
uint8_t bandplan_direction(const uint32_t rx, const uint32_t tx);

/**
 * @param dir: enum shiftDirection.
 * @return the direction after it in the order simplex, plus, minus.
 */
uint8_t bandplan_nextDirection(const uint8_t dir);

/**
 * @param rx: RX frequency.
 * @param dir: enum shiftDirection.
 * @param offset: magnitude of the offset.
 * @return the TX frequency, not checked against the radio's bands.
 */
uint32_t bandplan_txFrequency(const uint32_t rx, const uint8_t dir,
                              const uint32_t offset);

#ifdef __cplusplus
}
#endif

#endif // BANDPLAN_H

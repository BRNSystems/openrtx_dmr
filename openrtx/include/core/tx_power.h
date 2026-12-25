/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TX_POWER_H
#define TX_POWER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Master TX power levels. The value is stored in the settings, so new
 * levels are appended; tx_power_level_next() gives the order on the radio,
 * lowest first. The levels below 50 mW are estimates, not measured: see
 * docs/specs/tx-power-low.md.
 */
enum tx_power_level {
    TX_POWER_50_MW = 0,
    TX_POWER_250_MW,
    TX_POWER_500_MW,
    TX_POWER_750_MW,
    TX_POWER_1_W,
    TX_POWER_2_W,
    TX_POWER_3_W,
    TX_POWER_LEVEL_7,
    TX_POWER_LEVEL_8,
    TX_POWER_CUSTOM,
    TX_POWER_25_MW, ///< Estimate, below the calibrated 250 mW point.
    TX_POWER_10_MW, ///< Estimate.
    TX_POWER_5_MW,  ///< Estimate.
    TX_POWER_1_MW,  ///< Estimate.
    TX_POWER_MIN,   ///< Power control at zero: the PA unbiased.
    TX_POWER_LEVEL_COUNT,
};

/** Return the nominal master power limit in mW for this target and level. */
uint32_t tx_power_level_mw(uint8_t level);

/** Return a short UI label for a master power level. */
const char *tx_power_level_label(uint8_t level);

/**
 * The level after or before another one, in the order shown on the radio
 * (lowest first), wrapping round.
 *
 * @param level: enum tx_power_level; an unknown value gives the lowest.
 * @param up: to the next higher level, else the next lower one.
 * @param custom: Custom APC is in the cycle, after the highest level.
 * @return enum tx_power_level.
 */
uint8_t tx_power_level_next(uint8_t level, bool up, bool custom);

/**
 * Range of the settings_t txLowTrim, APC units added to the levels below
 * 50 mW once measured on the radio.
 */
enum txLowTrimRange {
    TX_LOW_TRIM_MIN = -8,
    TX_LOW_TRIM_MAX = 8,
};

/**
 * Power control of a level below 50 mW, as a fraction of that of 50 mW,
 * per mille: an estimate, docs/specs/tx-power-low.md.
 *
 * @param level: TX_POWER_25_MW to TX_POWER_MIN.
 * @return the fraction, 0 for TX_POWER_MIN and the other levels.
 */
uint16_t tx_power_low_fraction(uint8_t level);

#ifdef __cplusplus
}
#endif

#endif // TX_POWER_H

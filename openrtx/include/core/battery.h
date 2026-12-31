/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

/**
 * This function computes the battery's state of charge given its current voltage.
 * @param vbat: battery voltage in millivolt.
 * @return state of charge percentage, from 0% to 100%.
 */
uint8_t battery_getCharge(uint16_t vbat);

/**
 * Range of the settings_t vbatTrim, in steps of BATTERY_TRIM_STEP_MV.
 */
enum batteryTrimRange {
    BATTERY_TRIM_MIN = -30,    ///< -0.30 V.
    BATTERY_TRIM_MAX = 30,     ///< +0.30 V.
    BATTERY_TRIM_STEP_MV = 10, ///< Millivolt per step.
};

/**
 * Correct a battery reading by the user's calibration trim.
 *
 * @param vbat: battery voltage read, in millivolt.
 * @param trim: steps of BATTERY_TRIM_STEP_MV to add, may be negative.
 * @return the corrected voltage in millivolt, 0 if it would go below 0.
 */
uint16_t battery_trim(const uint16_t vbat, const int8_t trim);

/**
 * Tell whether to warn of a low battery: at 20, 10 and 5 %, once each until
 * it is charged again.
 *
 * @param charge: charge in percent.
 * @param warned: warnings given so far, 0 at first, kept by the caller.
 * @return true to warn now.
 */
bool battery_warning(const uint8_t charge, uint8_t *warned);

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* BATTERY_H */

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RSSI_H
#define RSSI_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Limits of the squelch in dBm and of the per-band RSSI offsets.
 */
// clang-format off
enum rssiLimits {
    RSSI_SQL_MIN    = -127, ///< Lowest squelch, old level 0.
    RSSI_SQL_MAX    = -61,  ///< Highest squelch, old level 15.
    RSSI_SQL_LEVELS = 15,   ///< Highest old squelch level.
    RSSI_OFFSET_MAX = 50,   ///< Largest offset either way, in dB.
};
// clang-format on

/**
 * Level of S9 on the S-meter, settings.sMeterScale.
 */
enum sMeterScale {
    SMETER_S9_73 = 0, ///< S9 at -73 dBm.
    SMETER_S9_93 = 1, ///< S9 at -93 dBm, IARU Region 1 above 30 MHz.
};

/**
 * Size of the buffer rssi_sUnitName() fills, terminator included:
 * "S9+60" at most.
 */
#define RSSI_SUNIT_NAME_SIZE 8

/**
 * Check that a squelch level in dBm is in RSSI_SQL_MIN..RSSI_SQL_MAX.
 *
 * @param dbm: squelch level in dBm.
 * @return true if it is.
 */
bool rssi_sqlValid(const int16_t dbm);

/**
 * Check that an RSSI offset is within RSSI_OFFSET_MAX dB either way.
 *
 * @param offset: offset in dB.
 * @return true if it is.
 */
bool rssi_offsetValid(const int16_t offset);

/**
 * The squelch in dBm that an old 0-15 squelch level stood for.
 *
 * @param level: old squelch level, 0-15; higher values count as 15.
 * @return the squelch level in dBm.
 */
int8_t rssi_sqlFromLevel(const uint8_t level);

/**
 * The nearest old 0-15 squelch level of a squelch in dBm, for the squelch
 * bar of the main screen.
 *
 * @param dbm: squelch level in dBm, clamped to the valid range.
 * @return the level, 0-15.
 */
uint8_t rssi_sqlToLevel(const int8_t dbm);

/**
 * Move a squelch level by some dB, stopping at the ends of the range.
 *
 * @param dbm: current squelch level in dBm.
 * @param delta: change in dB.
 * @return the new squelch level in dBm.
 */
int8_t rssi_sqlStep(const int8_t dbm, const int8_t delta);

/**
 * Next state of an RF squelch with hysteresis: it opens when the RSSI is more
 * than the hysteresis above the opening level and closes when it is more than
 * the hysteresis below it, so a signal at the level does not make it flap.
 *
 * @param open: current state, true if open.
 * @param rssi: current RSSI, in dBm.
 * @param sql: squelch opening level, in dBm.
 * @param hysteresis: hysteresis either way, in dB.
 * @return the new state, true if open.
 */
bool rssi_sqlUpdate(const bool open, const rssi_t rssi, const rssi_t sql,
                    const uint8_t hysteresis);

/**
 * The offset that applies on a receive frequency: VHF below 300 MHz, UHF
 * from 300 MHz.
 *
 * @param freq: receive frequency in Hz.
 * @param vhf: offset for VHF, in dB.
 * @param uhf: offset for UHF, in dB.
 * @return the offset of the band of the frequency.
 */
int8_t rssi_bandOffset(const freq_t freq, const int8_t vhf, const int8_t uhf);

/**
 * Name the S-unit of a level: "S0" to "S9", then "S9+N" with the dB above
 * S9. S9 is -73 dBm and an S-unit is 6 dB, as rssiToSlevel().
 *
 * @param dbm: level in dBm.
 * @param buf: destination, at least RSSI_SUNIT_NAME_SIZE bytes.
 */
void rssi_sUnitName(const rssi_t dbm, char *buf);

/**
 * The level to give rssi_sUnitName() and rssiToSlevel(), whose S9 is -73 dBm,
 * so that they read on a scale.
 *
 * @param dbm: level in dBm.
 * @param scale: enum sMeterScale; other values count as SMETER_S9_73.
 * @return the level for the S-meter.
 */
rssi_t rssi_sMeterLevel(const rssi_t dbm, const uint8_t scale);

/**
 * Replace the values a settings block from before the dBm squelch does not
 * hold: a squelch out of range by the dBm of the old 0-15 level, an offset
 * out of range by 0.
 *
 * @param sqlDbm: squelch in dBm, updated.
 * @param sqlLevel: old squelch level of the same block.
 * @param offsetVhf: VHF offset, updated.
 * @param offsetUhf: UHF offset, updated.
 */
void rssi_checkSettings(int8_t *sqlDbm, const uint8_t sqlLevel,
                        int8_t *offsetVhf, int8_t *offsetUhf);

#ifdef __cplusplus
}
#endif

#endif // RSSI_H

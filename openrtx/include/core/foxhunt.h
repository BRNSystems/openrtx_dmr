/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FOXHUNT_H
#define FOXHUNT_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/gps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Fox hunt: a beep whose pitch follows the signal level, and the strongest
 * level so far with the position where it was heard. No hardware access;
 * the screen is ui_foxhunt.c.
 */

// clang-format off
enum foxhuntLimits {
    FOXHUNT_PITCH_DEFAULT  = 0,   ///< Pitch range index of 400-1600 Hz.
    FOXHUNT_TOP_DEFAULT    = 0,   ///< Top index of -40 dBm.
    FOXHUNT_PERIOD_DEFAULT = 0,   ///< Beep period index of 600 ms.
    FOXHUNT_VOLUME_DEFAULT = 0,   ///< Beep volume index: the speaker's.
    FOXHUNT_VOLUME_FOLLOW  = 0,   ///< foxhunt_volume(): no fixed level.
};
// clang-format on

/**
 * Strongest level heard and where.
 */
struct foxhunt {
    long long nextBeep; ///< Tick of the next beep.
    int32_t maxLat;     ///< Latitude at the maximum, millionths of a degree.
    int32_t maxLon;     ///< Longitude at the maximum, millionths of a degree.
    rssi_t max;         ///< Strongest level since the reset, dBm.
    bool hasMax;        ///< A level was recorded since the reset.
    bool hasMaxPos;     ///< maxLat and maxLon hold the position of max.
};

#define FOXHUNT_EAR_MS 125 ///< From one foxhunt_earPitch() to the next.

/**
 * The levels of the last seconds, for a tone that follows small changes:
 * turning with a directional antenna, or with the radio at the body.
 */
struct foxhuntEar {
    float low;      ///< Weakest level lately, dBm; it rises slowly.
    float high;     ///< Strongest level lately, dBm; it falls slowly.
    int32_t sum;    ///< Of the levels since the last tone.
    uint16_t count; ///< Number of them.
    bool running;   ///< low and high are valid.
};

/**
 * Number of pitch ranges foxhunt_pitch() knows.
 *
 * @return number of ranges.
 */
uint8_t foxhunt_pitchRangeCount(void);

/**
 * Lowest and highest pitch of a pitch range, as the settings store it.
 *
 * @param range: pitch range index; an unknown one gives the default.
 * @param low: lowest pitch, Hz, written.
 * @param high: highest pitch, Hz, written.
 */
void foxhunt_pitchRange(const uint8_t range, uint16_t *low, uint16_t *high);

/**
 * Number of top levels foxhunt_topDbm() knows.
 *
 * @return number of top levels.
 */
uint8_t foxhunt_topCount(void);

/**
 * Level at which the pitch reaches the top of its range, for a top index as
 * the settings store it.
 *
 * @param index: top index; an unknown one gives the default.
 * @return level, dBm: -40, -30, -50 or -60.
 */
rssi_t foxhunt_topDbm(const uint8_t index);

/**
 * Number of beep periods foxhunt_periodMs() knows.
 *
 * @return number of periods.
 */
uint8_t foxhunt_periodCount(void);

/**
 * Time from one beep to the next, for a period index as the settings store
 * it.
 *
 * @param index: period index; an unknown one gives the default.
 * @return period, ms: 600, 300, 1000 or 1500.
 */
uint16_t foxhunt_periodMs(const uint8_t index);

/**
 * Number of beep volumes foxhunt_volume() knows.
 *
 * @return number of volumes.
 */
uint8_t foxhunt_volumeCount(void);

/**
 * Loudness of the beep, for a volume index as the settings store it.
 *
 * @param index: volume index; an unknown one gives the default.
 * @return FOXHUNT_VOLUME_FOLLOW to follow the speaker volume, else a fixed
 * level in percent: 25, 50, 75 or 100.
 */
uint8_t foxhunt_volume(const uint8_t index);

/**
 * Pitch of the beep for a level: the low end of the range at the squelch
 * level, rising linearly to the high end at the top level, and held there
 * above it.
 *
 * @param level: signal level, dBm.
 * @param squelch: squelch level, dBm.
 * @param top: level of the highest pitch, dBm.
 * @param range: pitch range index.
 * @return pitch in Hz, or 0 below the squelch: no beep.
 */
uint16_t foxhunt_pitch(const rssi_t level, const rssi_t squelch,
                       const rssi_t top, const uint8_t range);

/**
 * Add a level, as often as there is one.
 *
 * @param level: signal level, dBm.
 */
void foxhunt_earAdd(struct foxhuntEar *ear, const rssi_t level);

/**
 * Pitch for the mean of the levels since the last call, to be made every
 * FOXHUNT_EAR_MS: the low end of the range for the weakest level of the last
 * seconds, the high end for the strongest one.
 *
 * @param ear: all zero before the first call.
 * @param squelch: squelch level, dBm.
 * @param range: pitch range index.
 * @return pitch in Hz, or 0 below the squelch: no tone.
 */
uint16_t foxhunt_earPitch(struct foxhuntEar *ear, const rssi_t squelch,
                          const uint8_t range);

/**
 * Forget the maximum and its position.
 *
 * @param fox: fox hunt state.
 */
void foxhunt_reset(struct foxhunt *fox);

/**
 * Record a level: a new maximum keeps the current position, if the GPS has
 * one; a maximum without a position does not keep an older one.
 *
 * @param fox: fox hunt state.
 * @param level: signal level, dBm.
 * @param gps: GPS state, NULL without a GPS.
 * @return true if the level is a new maximum.
 */
bool foxhunt_update(struct foxhunt *fox, const rssi_t level, const gps_t *gps);

/**
 * Check whether a beep is due, and if it is, schedule the next one a period
 * later. The first call is always due.
 *
 * @param fox: fox hunt state.
 * @param now: current tick, ms.
 * @param period: time to the next beep, ms.
 * @return true if a beep is due now.
 */
bool foxhunt_beepDue(struct foxhunt *fox, const long long now,
                     const uint16_t period);

#ifdef __cplusplus
}
#endif

#endif // FOXHUNT_H

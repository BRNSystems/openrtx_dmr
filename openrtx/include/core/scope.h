/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCOPE_H
#define SCOPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "interfaces/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Band scope arithmetic: the frequency of each bin, the bins outside the
 * bands of the radio, peak hold, the strongest bin and the bar height. No
 * hardware access; the sweep itself is rtx/OpMode_Scope.
 */

// clang-format off
enum scopeLimits {
    SCOPE_BINS_MAX     = 128,  ///< Most bins in a sweep.
    SCOPE_NO_LEVEL     = -128, ///< Level of a bin outside the bands.
    SCOPE_FLOOR_DBM    = -127, ///< Level at the bottom of a bar.
    SCOPE_TOP_DBM      = -47,  ///< Level at the top of a bar.
    SCOPE_PEAK_DECAY   = 1,    ///< Peak hold decay, dB per sweep.
    SCOPE_STEP_DEFAULT = 3,    ///< Step index of 12.5 kHz.
    SCOPE_BINS_DEFAULT = 1,    ///< Bins index of 64 bins.
};
// clang-format on

/**
 * One sweep, as the rtx thread publishes it: the level of each bin.
 */
struct scopeSweep {
    uint32_t seq;                 ///< Sweep number, one more for each sweep.
    freq_t first;                 ///< Frequency of bin 0, Hz.
    uint32_t step;                ///< Spacing of the bins, Hz.
    uint8_t bins;                 ///< Number of bins.
    int8_t level[SCOPE_BINS_MAX]; ///< dBm per bin, SCOPE_NO_LEVEL off band.
};

/**
 * Number of bin steps scope_stepHz() knows.
 *
 * @return number of steps.
 */
uint8_t scope_stepCount(void);

/**
 * Spacing of the bins for a step index, as the settings store it.
 *
 * @param index: step index; an unknown index gives the default step.
 * @return step in Hz.
 */
uint32_t scope_stepHz(const uint8_t index);

/**
 * Number of bin counts scope_binCount() knows.
 *
 * @return number of bin counts.
 */
uint8_t scope_binCountCount(void);

/**
 * Number of bins for a bins index, as the settings store it.
 *
 * @param index: bins index; an unknown index gives the default count.
 * @return number of bins, 32 to SCOPE_BINS_MAX.
 */
uint8_t scope_binCount(const uint8_t index);

/**
 * Frequency of the first bin of a sweep centred on a frequency: the centre
 * is bin bins / 2.
 *
 * @param center: centre frequency, Hz.
 * @param step: spacing of the bins, Hz.
 * @param bins: number of bins.
 * @return frequency of bin 0, Hz; 0 if the span would start below 0 Hz.
 */
freq_t scope_firstFreq(const freq_t center, const uint32_t step,
                       const uint8_t bins);

/**
 * Frequency of a bin.
 *
 * @param sweep: the sweep.
 * @param bin: index of the bin.
 * @return frequency, Hz.
 */
freq_t scope_binFreq(const struct scopeSweep *sweep, const uint8_t bin);

/**
 * Check that the radio receives on a frequency: inside its VHF or UHF band,
 * the same test as the host link and the UI apply.
 *
 * @param freq: frequency, Hz.
 * @param hw: hardware information of the radio.
 * @return true if the frequency is inside a band.
 */
bool scope_inBand(const freq_t freq, const hwInfo_t *hw);

/**
 * Update the peak hold of each bin with a sweep: a bin rises at once to a
 * higher level and falls by SCOPE_PEAK_DECAY dB per sweep, never below the
 * level of the sweep. Bins outside the bands hold SCOPE_NO_LEVEL.
 *
 * @param peak: peak of each bin, updated.
 * @param level: levels of the sweep.
 * @param bins: number of bins.
 */
void scope_updatePeaks(int8_t *peak, const int8_t *level, const size_t bins);

/**
 * Find the strongest bin; the first one of equal levels.
 *
 * @param level: level of each bin.
 * @param bins: number of bins.
 * @return index of the bin, or -ENOENT if every bin is outside the bands.
 */
int scope_strongest(const int8_t *level, const size_t bins);

/**
 * Round a frequency to the nearest multiple of a step, for re-centring the
 * VFO on the marker.
 *
 * @param freq: frequency, Hz.
 * @param step: step, Hz.
 * @return the rounded frequency, Hz.
 */
freq_t scope_roundToStep(const freq_t freq, const uint32_t step);

/**
 * Height of the bar of a level, SCOPE_FLOOR_DBM to SCOPE_TOP_DBM mapped
 * onto 0 to a full height.
 *
 * @param level: level, dBm; SCOPE_NO_LEVEL gives 0.
 * @param height: full height, pixels.
 * @return bar height, 0 to height.
 */
uint16_t scope_barHeight(const int8_t level, const uint16_t height);

#ifdef __cplusplus
}
#endif

#endif // SCOPE_H

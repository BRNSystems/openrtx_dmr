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
    SCOPE_STEP_DEFAULT = 3,    ///< Step index of 12.5 kHz.
    SCOPE_BINS_DEFAULT = 1,    ///< Bins index of 64 bins.
    SCOPE_SETTLE_DEFAULT = 0,  ///< Settle index of 500 us.
    SCOPE_DECAY_DEFAULT  = 0,  ///< Peak decay index of 1 dB a sweep.
    SCOPE_RANGE_DEFAULT  = 0,  ///< Bar top index of -47 dBm.
    SCOPE_CAPTURE_MAX    = 3,  ///< Highest capture margin index.
    SCOPE_CAPTURE_HYST   = 6,  ///< A signal is gone this far below, dB.
};
// clang-format on

/**
 * Bins the capture leaves alone, one bit per bin.
 */
struct scopeIgnore {
    uint8_t bits[SCOPE_BINS_MAX / 8];
};

/**
 * One sweep, as the rtx thread publishes it: the level of each bin.
 */
struct scopeSweep {
    uint32_t seq;                 ///< Sweep number, one more for each sweep.
    freq_t first;                 ///< Frequency of bin 0, Hz.
    uint32_t step;                ///< Spacing of the bins, Hz.
    int32_t wrapHz;               ///< Added to the wrapped bins, 0: none.
    uint8_t bins;                 ///< Number of bins.
    uint8_t wrapBin;              ///< First bin at or above the wrap.
    uint8_t wrapBelow;            ///< The bins below wrapBin wrap, not above.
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
 * Number of settle times scope_settleUs() knows.
 *
 * @return number of settle times.
 */
uint8_t scope_settleCount(void);

/**
 * Time the receiver is left to settle after each retune, before the level
 * of a bin is read, for a settle index as the settings store it.
 *
 * @param index: settle index; an unknown index gives the default.
 * @return settle time, us: 500, 250, 1000 or 2000.
 */
uint16_t scope_settleUs(const uint8_t index);

/**
 * Number of peak decays scope_decayDb() knows.
 *
 * @return number of peak decays.
 */
uint8_t scope_decayCount(void);

/**
 * Fall of the peak hold per sweep, for a decay index as the settings store
 * it.
 *
 * @param index: decay index; an unknown index gives the default.
 * @return decay, dB per sweep: 1, 2 or 4, or 0 to hold the peaks.
 */
uint8_t scope_decayDb(const uint8_t index);

/**
 * Number of bar ranges scope_topDbm() knows.
 *
 * @return number of ranges.
 */
uint8_t scope_rangeCount(void);

/**
 * Level at the top of a full bar, for a range index as the settings store
 * it; the bottom stays at SCOPE_FLOOR_DBM.
 *
 * @param index: range index; an unknown index gives the default.
 * @return level, dBm: -47, -37, -57 or -67.
 */
int8_t scope_topDbm(const uint8_t index);

/**
 * Wrap the bins of a sweep that pass the edge of the band holding its
 * centre on to the other band: past the top of VHF on to the bottom of UHF,
 * below the bottom of VHF on to the top of UHF, and the same way from UHF.
 * A radio with one band wraps on to the other edge of that band. Sets
 * wrapHz, wrapBin and wrapBelow from first, step and bins; no wrap if the
 * sweep stays inside the band or its centre is outside every band.
 *
 * @param sweep: the sweep, first, step and bins set.
 * @param hw: hardware information of the radio.
 */
void scope_setWrap(struct scopeSweep *sweep, const hwInfo_t *hw);

/**
 * Frequency of a bin, wrapped if scope_setWrap() set a wrap.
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
 * higher level and falls by decay dB per sweep, never below the
 * level of the sweep. Bins outside the bands hold SCOPE_NO_LEVEL.
 *
 * @param peak: peak of each bin, updated.
 * @param level: levels of the sweep.
 * @param bins: number of bins.
 * @param decay: fall per sweep, dB; 0 holds the peaks.
 */
void scope_updatePeaks(int8_t *peak, const int8_t *level, const size_t bins,
                       const uint8_t decay);

/**
 * Find the strongest bin; the first one of equal levels.
 *
 * @param level: level of each bin.
 * @param bins: number of bins.
 * @return index of the bin, or -ENOENT if every bin is outside the bands.
 */
int scope_strongest(const int8_t *level, const size_t bins);

/**
 * Margin of the capture for a capture index, as the settings store it.
 *
 * @param index: capture index.
 * @return level above the noise of a signal to listen on, dB: 10, 15 or 20;
 * 0, no capture, for index 0 and an unknown one.
 */
uint8_t scope_captureDb(const uint8_t index);

/**
 * Noise level of a sweep: the median of the bins inside the bands.
 *
 * @param level: level of each bin.
 * @param bins: number of bins, at most SCOPE_BINS_MAX.
 * @return level, dBm; SCOPE_NO_LEVEL if every bin is outside the bands.
 */
int8_t scope_noise(const int8_t *level, const size_t bins);

/**
 * Find the signal to listen on: the strongest bin at or above a level that
 * is not ignored. An ignored signal keeps its neighbours that reach the
 * level ignored too, and is free again once SCOPE_CAPTURE_HYST below it.
 *
 * @param ignore: ignored bins, updated.
 * @param level: level of each bin.
 * @param bins: number of bins, at most SCOPE_BINS_MAX.
 * @param threshold: level of a signal, dBm.
 * @return index of the bin, or -ENOENT without a signal.
 */
int scope_capture(struct scopeIgnore *ignore, const int8_t *level,
                  const size_t bins, const int16_t threshold);

/**
 * Leave a signal alone until it is gone.
 *
 * @param ignore: ignored bins, updated.
 * @param bin: bin of the signal, below SCOPE_BINS_MAX.
 */
void scope_ignore(struct scopeIgnore *ignore, const uint8_t bin);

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
 * Number of span presets scope_presetNext() steps through.
 * @return number of presets.
 */
uint8_t scope_presetCount(void);

/**
 * Step to the next span preset: a step and a bin count chosen together,
 * from one channel and its neighbours to most of a band. A geometry that
 * is no preset goes to the first one; the last preset goes back to it.
 * @param step: step index as the settings store it, updated.
 * @param bins: bins index as the settings store it, updated.
 * @return index of the preset now set.
 */
uint8_t scope_presetNext(uint8_t *step, uint8_t *bins);

/**
 * Height of the bar of a level, SCOPE_FLOOR_DBM to top mapped onto 0 to a
 * full height.
 *
 * @param level: level, dBm; SCOPE_NO_LEVEL gives 0.
 * @param top: level of a full bar, dBm, above SCOPE_FLOOR_DBM.
 * @param height: full height, pixels.
 * @return bar height, 0 to height.
 */
uint16_t scope_barHeight(const int8_t level, const int8_t top,
                         const uint16_t height);

#ifdef __cplusplus
}
#endif

#endif // SCOPE_H

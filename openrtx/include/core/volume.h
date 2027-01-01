/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VOLUME_H
#define VOLUME_H

#include <stdbool.h>
#include <stdint.h>
#include "core/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * From the volume, 0 to 255, to the two gains of the audio chip,
 * docs/specs/volume.md.
 */

#define VOLUME_DAC_MAX 31      ///< Highest DAC gain, in steps of 1.5 dB.
#define VOLUME_DAC_OFF (-31)   ///< DAC gain that switches the output off.
#define VOLUME_OFF_BELOW 8     ///< Volumes below this one are off.

/**
 * Gains for a volume.
 */
struct volumeGain {
    int8_t dac;   ///< DAC gain in steps of 1.5 dB, VOLUME_DAC_OFF for off.
    uint8_t line; ///< Line output gain in steps of 2 dB, 0 to 2.
};

/**
 * @param s: the settings.
 * @param volume: the volume, 0 to 255.
 * @return the gains for it.
 */
struct volumeGain volume_gain(const settings_t *s, const uint8_t volume);

/**
 * Whether a volume differs enough from the one applied: the last step of the
 * knob is its noise.
 *
 * @param applied: volume applied last.
 * @param volume: volume now.
 * @return true to apply it.
 */
bool volume_moved(const uint8_t applied, const uint8_t volume);

#ifdef __cplusplus
}
#endif

#endif /* VOLUME_H */

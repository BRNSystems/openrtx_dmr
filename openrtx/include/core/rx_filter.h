/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RX_FILTER_H
#define RX_FILTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/audio_path.h"
#include "core/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Equalizer and tone notch for received voice that passes through the MCU
 * (docs/specs/rx-filter.md).
 */

#define RX_EQ_STEPS 4            ///< Steps of a band up, and down.
#define RX_EQ_STEP_DB 3          ///< Size of a step.
#define RX_NOTCH_HZ_MIN 300      ///< Lowest frequency of the notch.
#define RX_NOTCH_HZ_MAX 3000     ///< Highest one.
#define RX_NOTCH_HZ_STEP 10      ///< Step of the setting.
#define RX_NOTCH_HZ_DEFAULT 1000 ///< Until it is set.

/**
 * Settings of the filter, as in settings_t.
 */
struct rxFilterConfig {
    uint16_t notchHz; ///< Frequency of the manual notch.
    int8_t bass;      ///< Steps of RX_EQ_STEP_DB.
    int8_t mid;       ///< Steps of RX_EQ_STEP_DB.
    int8_t treble;    ///< Steps of RX_EQ_STEP_DB.
    uint8_t notch;    ///< enum rxNotch.
};

/**
 * A filter while audio is heard, on the heap.
 */
struct rxFilter;

/**
 * @param s: the settings.
 * @return true if a filter is switched on.
 */
bool rxFilter_wanted(const settings_t *s);

/**
 * Filter for a voice decoder: only for received audio, not for prompts and
 * playbacks, and only while the settings want one.
 *
 * @param path: the path to the speaker.
 * @param discriminator: the samples are those of the FM discriminator, which
 * need the low cut and the de-emphasis of voice too.
 * @return the filter, or NULL to leave the audio as it is.
 */
struct rxFilter *rxFilter_create(const pathId path, const bool discriminator);

/**
 * Filter audio in place, with the settings of now.
 *
 * @param filter: the filter, or NULL for nothing to do.
 * @param samples: samples at 8 kHz.
 * @param count: their number.
 */
void rxFilter_process(struct rxFilter *filter, int16_t *samples,
                      const size_t count);

/**
 * Free a filter.
 *
 * @param filter: the filter, or NULL.
 */
void rxFilter_destroy(struct rxFilter *filter);

#ifdef __cplusplus
}
#endif

#endif // RX_FILTER_H

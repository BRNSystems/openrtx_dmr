/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FREQ_TRIM_H
#define FREQ_TRIM_H

#include <stdint.h>
#include "core/datatypes.h"

/**
 * Correction of the radio's reference oscillator, docs/specs/freq-trim.md.
 * An oscillator off by some parts per million puts every frequency off by as
 * many, so one trim serves both bands, reception and transmission.
 */

#define FREQ_TRIM_MAX 100 ///< Largest trim either way: 10 ppm.

/**
 * Frequency to tune to, for the radio to be on the one wanted.
 *
 * @param freq: frequency wanted, Hz.
 * @param trim: settings_t.freqTrim, 0.1 ppm; above 0 for a radio that is low.
 * @return the frequency to set, Hz.
 */
static inline freq_t freqTrim_apply(const freq_t freq, const int8_t trim)
{
    return (freq_t)((int64_t)freq + (((int64_t)freq * trim) / 10000000));
}

#endif // FREQ_TRIM_H

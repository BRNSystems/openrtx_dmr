/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CONVERTER_H
#define CONVERTER_H

#include "core/datatypes.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * An up or down converter between the antenna and the radio, docs/specs/
 * converter.md. The radio is tuned as ever, inside its bands; what it shows and
 * speaks is the frequency at the antenna: the tuned one and the offset.
 */

#define CONVERTER_UNIT_HZ 100           ///< Unit of settings_t.converterOffset.
#define CONVERTER_OFFSET_MAX 1000000000 ///< Either way: 100 GHz.
#define CONVERTER_TEXT_SIZE 16 ///< Of a frequency: "C-100000.00000", NUL.

/**
 * @param s: the settings.
 * @return true while frequencies are shown with an offset. Never without
 * CONFIG_CONVERTER.
 */
bool converter_active(const settings_t *s);

/**
 * @param s: the settings.
 * @return true when nothing is to be transmitted, because the converter in the
 * antenna line would be destroyed.
 */
bool converter_txBlocked(const settings_t *s);

/**
 * Frequency at the antenna.
 *
 * @param s: the settings.
 * @param tuned: frequency the radio is tuned to, Hz.
 * @return the frequency to show, Hz: the tuned one without a converter.
 */
int64_t converter_shown(const settings_t *s, const freq_t tuned);

/**
 * Frequency to tune to for one typed in as the radio shows it. The keypad has
 * three digits before the point: the thousands of MHz are found by the radio,
 * since all its bands are below 1000 MHz.
 *
 * @param s: the settings.
 * @param typed: frequency typed, Hz.
 * @return the frequency to tune to, Hz, which may be outside the bands.
 */
freq_t converter_tuned(const settings_t *s, const freq_t typed);

/**
 * A frequency or an offset in MHz with 5 decimals.
 *
 * @param buf: the text, "-125.00000".
 * @param size: its bytes, at most CONVERTER_TEXT_SIZE are used.
 * @param freq: Hz.
 */
void converter_format(char *buf, const size_t size, const int64_t freq);

/**
 * The frequency shown for a tuned one in MHz, with a C before it while there is
 * a converter.
 *
 * @param buf: the text, "C10489.55000".
 * @param size: its bytes, at most CONVERTER_TEXT_SIZE are used.
 * @param s: the settings.
 * @param tuned: frequency the radio is tuned to, Hz.
 */
void converter_label(char *buf, const size_t size, const settings_t *s,
                     const freq_t tuned);

/**
 * Read an offset typed in MHz, with up to 4 decimals.
 *
 * @param text: "9750.0123", "-125".
 * @param offset: set to the offset, in CONVERTER_UNIT_HZ.
 * @return 0, -EINVAL for another text, -ERANGE beyond CONVERTER_OFFSET_MAX.
 */
int converter_parse(const char *text, int32_t *offset);

#ifdef __cplusplus
}
#endif

#endif // CONVERTER_H

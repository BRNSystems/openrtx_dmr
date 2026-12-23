/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DCS_H
#define DCS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Kind of sub-audio tone of a channel: a CTCSS tone, or a DCS code sent
 * normal or inverted. The tone index of the channel counts in ctcss_tone[]
 * for TONE_CTCSS and in dcs_codes[] for the other two.
 */
enum toneType {
    TONE_CTCSS   = 0,   ///< CTCSS tone.
    TONE_DCS     = 1,   ///< DCS code, normal polarity.
    TONE_DCS_INV = 2,   ///< DCS code, inverted polarity.
};

/**
 * Number of standard DCS codes.
 */
#define DCS_CODE_NUM 104

/**
 * The standard DCS codes, in increasing order. Each is a 9-bit value
 * written in octal, as the codes are named: 023 is "D023".
 */
extern const uint16_t dcs_codes[DCS_CODE_NUM];

/**
 * The 23-bit word a DCS code is sent as: the code in bits 8:0, the marker
 * 100 in bits 11:9, and the Golay(23,12) parity of those 12 bits in bits
 * 22:12. Bit 0 is the first on air.
 *
 * @param code: DCS code, 9 bits.
 * @return the 23-bit DCS word.
 */
uint32_t dcs_word(const uint16_t code);

/**
 * Step a tone through every CTCSS tone, then every DCS code normal, then
 * every DCS code inverted, wrapping around at both ends. A type or index out
 * of range restarts from the first CTCSS tone.
 *
 * @param type: tone type, enum toneType, updated.
 * @param index: index in ctcss_tone[] or dcs_codes[], updated.
 * @param up: true to step forward, false to step back.
 */
void dcs_stepTone(uint8_t *type, uint8_t *index, const bool up);

#ifdef __cplusplus
}
#endif

#endif // DCS_H

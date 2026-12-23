/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dcs.h"
#include "core/cps.h"

/*
 * Golay(23,12) generator polynomial, x^11 + x^10 + x^6 + x^5 + x^4 + x^2 + 1,
 * one of the two generators of the binary Golay code
 * (https://en.wikipedia.org/wiki/Binary_Golay_code). The AT1846S datasheet
 * example, 023 sent as 0x763813, confirms the choice (tests/unit/dcs.cpp).
 * First taken from RadioFoundry (MIT), drivers/rf/subaudio/subaudio.c,
 * https://github.com/radiofoundry/radiofoundry
 */
#define DCS_GOLAY_POLY 0xC75U
#define DCS_MARKER     0x800U   ///< Bits 11:9 of the word = 100.
#define DCS_DATA_BITS  12U
#define DCS_CODE_MASK  0x1FFU

const uint16_t dcs_codes[DCS_CODE_NUM] = {
    0023, 0025, 0026, 0031, 0032, 0036, 0043, 0047, 0051, 0053, 0054, 0065,
    0071, 0072, 0073, 0074, 0114, 0115, 0116, 0122, 0125, 0131, 0132, 0134,
    0143, 0145, 0152, 0155, 0156, 0162, 0165, 0172, 0174, 0205, 0212, 0223,
    0225, 0226, 0243, 0244, 0245, 0246, 0251, 0252, 0255, 0261, 0263, 0265,
    0266, 0271, 0274, 0306, 0311, 0315, 0325, 0331, 0332, 0343, 0346, 0351,
    0356, 0364, 0365, 0371, 0411, 0412, 0413, 0423, 0431, 0432, 0445, 0446,
    0452, 0454, 0455, 0462, 0464, 0465, 0466, 0503, 0506, 0516, 0523, 0526,
    0532, 0546, 0565, 0606, 0612, 0624, 0627, 0631, 0632, 0654, 0662, 0664,
    0703, 0712, 0723, 0731, 0732, 0734, 0743, 0754,
};

uint32_t dcs_word(const uint16_t code)
{
    const uint32_t data = DCS_MARKER | (code & DCS_CODE_MASK);
    uint32_t rem = data << (DCS_DATA_BITS - 1U);

    for (uint32_t bit = 22U; bit >= (DCS_DATA_BITS - 1U); bit--) {
        if ((rem & (1UL << bit)) != 0U)
            rem ^= (uint32_t)DCS_GOLAY_POLY << (bit - (DCS_DATA_BITS - 1U));
    }

    return (rem << DCS_DATA_BITS) | data;
}

/*
 * Number of tones of a type.
 */
static uint8_t toneCount(const uint8_t type)
{
    return (type == TONE_CTCSS) ? CTCSS_FREQ_NUM : DCS_CODE_NUM;
}

bool dcs_toneValid(const uint8_t type, const uint8_t index)
{
    return (type <= TONE_DCS_INV) && (index < toneCount(type));
}

uint16_t dcs_toneValue(const uint8_t type, const uint8_t index)
{
    if (type == TONE_CTCSS)
        return ctcss_tone[index];

    return dcs_codes[index];
}

void dcs_toneName(const uint8_t type, const uint8_t index, char *buf)
{
    const uint16_t value = dcs_toneValue(type, index);

    if (type == TONE_CTCSS) {
        // Up to 254.1 Hz: four digits with the point, no leading zero
        char *p = buf;
        if (value >= 1000U)
            *p++ = (char)('0' + (value / 1000U));
        *p++ = (char)('0' + ((value / 100U) % 10U));
        *p++ = (char)('0' + ((value / 10U) % 10U));
        *p++ = '.';
        *p++ = (char)('0' + (value % 10U));
        *p = '\0';
        return;
    }

    buf[0] = 'D';
    buf[1] = (char)('0' + ((value >> 6) & 0x7U));
    buf[2] = (char)('0' + ((value >> 3) & 0x7U));
    buf[3] = (char)('0' + (value & 0x7U));
    buf[4] = (type == TONE_DCS_INV) ? 'I' : 'N';
    buf[5] = '\0';
}

void dcs_stepTone(uint8_t *type, uint8_t *index, const bool up)
{
    if (!dcs_toneValid(*type, *index)) {
        *type = TONE_CTCSS;
        *index = 0;
        return;
    }

    if (up) {
        if (*index + 1U < toneCount(*type)) {
            *index += 1U;
            return;
        }

        *type = (*type == TONE_DCS_INV) ? TONE_CTCSS : (*type + 1U);
        *index = 0;
        return;
    }

    if (*index > 0U) {
        *index -= 1U;
        return;
    }

    *type = (*type == TONE_CTCSS) ? TONE_DCS_INV : (*type - 1U);
    *index = toneCount(*type) - 1U;
}

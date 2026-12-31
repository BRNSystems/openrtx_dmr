/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/converter.h"
#include "hwconfig.h"
#include <errno.h>
#include <stdio.h>

#define HZ_PER_MHZ 1000000
#define UNITS_PER_MHZ (HZ_PER_MHZ / CONVERTER_UNIT_HZ)
#define KEYPAD_RANGE_HZ 1000000000 ///< Three digits of MHz.
#define SHOWN_HZ 10                ///< Of the fifth decimal.

bool converter_active(const settings_t *s)
{
#ifdef CONFIG_CONVERTER
    return (s->converterOn != 0) && (s->converterOffset != 0);
#else
    (void)s;
    return false;
#endif
}

bool converter_txBlocked(const settings_t *s)
{
    return converter_active(s) && (s->converterTx == 0);
}

int64_t converter_shown(const settings_t *s, const freq_t tuned)
{
    if (!converter_active(s))
        return tuned;

    return tuned + ((int64_t)s->converterOffset * CONVERTER_UNIT_HZ);
}

freq_t converter_tuned(const settings_t *s, const freq_t typed)
{
    if (!converter_active(s))
        return typed;

    int64_t tuned = typed - ((int64_t)s->converterOffset * CONVERTER_UNIT_HZ);
    tuned %= KEYPAD_RANGE_HZ;
    if (tuned < 0)
        tuned += KEYPAD_RANGE_HZ;

    return (freq_t)tuned;
}

void converter_format(char *buf, const size_t size, const int64_t freq)
{
    const uint64_t value = (uint64_t)((freq < 0) ? -freq : freq);

    // The small printf of the radios has no 64 bit numbers
    snprintf(buf, size, "%s%lu.%05lu", (freq < 0) ? "-" : "",
             (unsigned long)(value / HZ_PER_MHZ),
             (unsigned long)((value % HZ_PER_MHZ) / SHOWN_HZ));
}

void converter_label(char *buf, const size_t size, const settings_t *s,
                     const freq_t tuned)
{
    size_t mark = 0;

    if (converter_active(s) && (size > 1)) {
        buf[0] = 'C';
        mark = 1;
    }
    converter_format(buf + mark, size - mark, converter_shown(s, tuned));
}

int converter_parse(const char *text, int32_t *offset)
{
    const bool negative = (*text == '-');
    int64_t value = 0;
    int32_t unit = 0; // Of the next decimal, 0 before the point
    size_t digits = 0;

    if (negative)
        text++;

    for (; *text != '\0'; text++) {
        if ((*text == '.') && (unit == 0)) {
            value *= UNITS_PER_MHZ;
            unit = UNITS_PER_MHZ;
            continue;
        }
        if ((*text < '0') || (*text > '9'))
            return -EINVAL;

        digits++;
        if (unit == 0) {
            value = (value * 10) + (*text - '0');
            if (value > (CONVERTER_OFFSET_MAX / UNITS_PER_MHZ))
                return -ERANGE;
        } else {
            unit /= 10;
            if (unit == 0)
                return -EINVAL;
            value += (int64_t)unit * (*text - '0');
        }
    }

    if (digits == 0)
        return -EINVAL;
    if (unit == 0) // No point
        value *= UNITS_PER_MHZ;
    if (value > CONVERTER_OFFSET_MAX)
        return -ERANGE;

    *offset = (int32_t)(negative ? -value : value);
    return 0;
}

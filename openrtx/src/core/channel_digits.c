/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/channel_digits.h"

/// Milliseconds of enum channelDigitsMode, 0 for never.
static const uint16_t waitMs[CHANNEL_DIGITS_NUM] = {
    [CHANNEL_DIGITS_2S] = 2000,
    [CHANNEL_DIGITS_1S] = 1000,
    [CHANNEL_DIGITS_4S] = 4000,
};

void channelDigits_type(struct channelDigits *digits, const uint8_t digit,
                        const long long now)
{
    if (digits->count == CHANNEL_DIGITS_MAX) {
        digits->count = 0;
        digits->number = 0;
    }

    digits->number = (uint16_t)((digits->number * 10U) + digit);
    digits->count++;
    digits->last = now;
}

void channelDigits_delete(struct channelDigits *digits, const long long now)
{
    if (digits->count == 0)
        return;

    digits->number /= 10U;
    digits->count--;
    digits->last = now;
}

bool channelDigits_due(const struct channelDigits *digits, const uint8_t mode,
                       const long long now)
{
    if ((digits->count == 0) || (mode >= CHANNEL_DIGITS_NUM)
        || (waitMs[mode] == 0))
        return false;

    return (now - digits->last) >= waitMs[mode];
}

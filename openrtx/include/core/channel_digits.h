/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHANNEL_DIGITS_H
#define CHANNEL_DIGITS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The number of a channel typed on the memory screen,
 * docs/specs/channel-tools.md.
 */

#define CHANNEL_DIGITS_MAX 4 ///< Digits of a number, one more starts anew.

/**
 * When the radio goes to the channel typed, setting channel_digits.
 */
enum channelDigitsMode {
    CHANNEL_DIGITS_2S = 0, ///< 2 s after the last digit.
    CHANNEL_DIGITS_1S,     ///< 1 s after it.
    CHANNEL_DIGITS_4S,     ///< 4 s after it.
    CHANNEL_DIGITS_ENTER,  ///< With Enter only.
    CHANNEL_DIGITS_OFF,    ///< Digits do nothing.
    CHANNEL_DIGITS_NUM,    ///< Number of choices, not a choice.
};

/**
 * What was typed. Zero it before use.
 */
struct channelDigits {
    long long last;  ///< Tick of the last digit.
    uint16_t number; ///< The number typed.
    uint8_t count;   ///< Its digits, 0 when nothing is typed.
};

/**
 * Type a digit.
 *
 * @param digits: what was typed.
 * @param digit: 0 to 9.
 * @param now: tick, ms.
 */
void channelDigits_type(struct channelDigits *digits, const uint8_t digit,
                        const long long now);

/**
 * Take the last digit back.
 *
 * @param digits: what was typed.
 * @param now: tick, ms.
 */
void channelDigits_delete(struct channelDigits *digits, const long long now);

/**
 * @param digits: what was typed.
 * @param mode: enum channelDigitsMode.
 * @param now: tick, ms.
 * @return true when it is time to go to the channel.
 */
bool channelDigits_due(const struct channelDigits *digits, const uint8_t mode,
                       const long long now);

#ifdef __cplusplus
}
#endif

#endif // CHANNEL_DIGITS_H

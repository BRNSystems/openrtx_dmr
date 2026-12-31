/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TONE_TAIL_H
#define TONE_TAIL_H

#include <stdint.h>

/**
 * Phase reversal of a CTCSS tone at the end of an over
 * (docs/specs/tone-tail.md). A tone generator whose phase cannot be set gets
 * there by running a little faster for a moment: a tone too fast by one hertz
 * gains a whole turn in a second.
 */

#define TONE_TAIL_SHIFT_MS 20 ///< Time the tone runs faster.

/**
 * How much faster it runs meanwhile.
 *
 * @param degrees: phase to gain, up to 180.
 * @return in 0.01 Hz.
 */
static inline uint16_t toneTail_shiftHz100(const uint16_t degrees)
{
    const uint32_t turn = 360UL * TONE_TAIL_SHIFT_MS;

    return (uint16_t)(((degrees * 100000UL) + (turn / 2)) / turn);
}

#endif // TONE_TAIL_H

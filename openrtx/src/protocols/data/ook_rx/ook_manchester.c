/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>

#include "protocols/data/ook.h"
#include "protocols/data/ook_decoders.h"

/*
 * Plain Manchester codes as ook_encode() sends them: a 1 is a mark then a
 * pause, a 0 the other way round, and 20 units of pause end the frame. There
 * is nothing else to know them by, so the pause has to fit, and short codes
 * are left alone.
 */

#define BITS_MIN 12U
#define PAUSE_UNITS 20U

/*
 * Unit: mean of a half bit, from the shortest time on.
 */
static uint32_t findUnit(const int16_t *t, const size_t count)
{
    uint32_t shortest = OOK_PULSE_MAX_US;
    uint32_t sum = 0;
    uint32_t halves = 0;

    for (size_t i = 0; i < count; i++) {
        const uint32_t length = abs(t[i]);
        if (length < shortest)
            shortest = length;
    }
    for (size_t i = 0; i < count; i++) {
        const uint32_t length = abs(t[i]);
        sum += length;
        halves += ((2U * length) > (3U * shortest)) ? 2U : 1U;
    }

    return sum / halves;
}

/*
 * Read the bits; the level of the half bit before the first time is a pause.
 */
static size_t readBits(const int16_t *t, const size_t count,
                       const uint32_t unit, const bool pauseFirst,
                       uint32_t *code)
{
    bool first = false; // Level of the first half of the bit
    size_t halves = pauseFirst ? 1U : 0U;

    *code = 0;
    for (size_t i = 0; i <= count; i++) {
        // The pause after the last mark may start with half a bit
        const bool level = (i < count) && (t[i] > 0);
        size_t n = 1;

        if (i == count) {
            if ((halves % 2U) == 0)
                break;
        } else if (ookTime_near(t[i], 2U * unit)
                   && ((uint32_t)abs(t[i]) > (3U * unit / 2U))) {
            n = 2;
        } else if (!ookTime_near(t[i], unit)) {
            return 0;
        }

        for (; n > 0; n--, halves++) {
            if ((halves % 2U) == 0) {
                first = level;
                continue;
            }
            if ((level == first) || (halves >= (2U * OOK_MAX_BITS)))
                return 0;
            *code = (*code << 1) | (first ? 1U : 0U);
        }
    }

    return halves / 2U;
}

bool ookManchester_decode(const struct ookTrain *train, struct ookMessage *m)
{
    const int16_t *t = train->times;
    size_t first = train->count - 1U;

    while ((first > 0) && (t[first - 1U] > -OOK_TRAIN_END_US))
        first--;
    const size_t count = train->count - 1U - first;
    if ((first == 0) || (count < BITS_MIN) || (count > (2U * OOK_MAX_BITS)))
        return false;

    const uint32_t unit = findUnit(&t[first], count);
    if ((unit < OOK_PULSE_MIN_US)
        || !ookTime_near(t[first - 1U], PAUSE_UNITS * unit))
        return false;

    uint32_t code;
    size_t bits = readBits(&t[first], count, unit, false, &code);
    if (bits < BITS_MIN)
        bits = readBits(&t[first], count, unit, true, &code);
    if (bits < BITS_MIN)
        return false;

    m->kind = OOK_KIND_REMOTE;
    m->protocol = OOK_PROTOCOL_MANCHESTER;
    m->id = code;
    m->argument = (uint8_t)bits;
    m->pulse_us = (uint16_t)unit;
    return true;
}

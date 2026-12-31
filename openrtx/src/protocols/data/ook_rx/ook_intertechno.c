/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>

#include "protocols/data/ook.h"
#include "protocols/data/ook_decoders.h"

/*
 * Self-learning sockets of Intertechno, KlikAanKlikUit, Nexa and others, as
 * ook_encode() sends them: a mark and a pause of 10 units, 32 bits of two
 * marks each with pauses of 1 and 5 units (5 and 1 for a 1), a mark and a
 * long pause. 26 bits of address, group, on or off, 4 bits of unit.
 */

#define BITS 32U
#define BIT_TIMES 4U
#define BIT_UNITS 8U
#define START_UNITS 10U
#define END_UNITS_MIN 20U
#define FRAME_TIMES (2U + (BITS * BIT_TIMES) + 2U)

bool ookIntertechno_decode(const struct ookTrain *train, struct ookMessage *m)
{
    if (train->count < FRAME_TIMES)
        return false;

    const int16_t *start = &train->times[train->count - FRAME_TIMES];
    const int16_t *bits = &start[2];
    uint32_t sum = 0;
    for (size_t i = 0; i < (BITS * BIT_TIMES); i++)
        sum += abs(bits[i]);

    const uint32_t unit = sum / (BITS * BIT_UNITS);
    if ((start[0] < 0) || (unit < OOK_PULSE_MIN_US)
        || !ookTime_near(start[1], START_UNITS * unit)
        || (train->times[train->count - 1U] > -(int32_t)(END_UNITS_MIN * unit)))
        return false;

    uint32_t word = 0;
    for (size_t i = 0; i < BITS; i++) {
        const int16_t *t = &bits[i * BIT_TIMES];
        const bool one = t[1] < t[3];

        if (!ookTime_near(t[0], unit) || !ookTime_near(t[2], unit)
            || !ookTime_near(t[1], one ? (5U * unit) : unit)
            || !ookTime_near(t[3], one ? unit : (5U * unit)))
            return false;
        word = (word << 1) | (one ? 1U : 0U);
    }

    // Group commands: the presets cannot send them
    if ((word & 0x20U) != 0)
        return false;

    m->kind = OOK_KIND_REMOTE;
    m->protocol = OOK_PROTOCOL_INTERTECHNO;
    m->id = word >> 6;
    m->extra = (word >> 4) & 1U;
    m->argument = word & 0x0FU;
    m->pulse_us = (uint16_t)unit;
    return true;
}

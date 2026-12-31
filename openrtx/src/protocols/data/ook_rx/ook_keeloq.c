/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>

#include "protocols/data/ook_decoders.h"

/*
 * KeeLoq rolling codes, from the data sheet of the Microchip encoder HCS301
 * (DS21143B, figure 4-1): a preamble, a header pause of 10 units, then 66
 * bits of 3 units that begin with a mark of 1 or 2. Only the shape is
 * looked at. Neither code nor serial number leave this file: such a signal
 * must not be kept in a way that lets it be sent again.
 *
 * Enough of the bits in a row count as one too, so that a frame damaged by
 * noise is not listed as unknown, with its times.
 */

#define RUN_MIN 40U ///< Bits in a row; the fixed codes have 32 at most.
#define BIT_UNITS 3U
#define UNIT_MIN 90U
#define UNIT_MAX 500U

static bool isBit(const int16_t mark, const int16_t pause,
                  const uint32_t period)
{
    const uint32_t unit = period / BIT_UNITS;
    const bool wide = ((uint32_t)mark * 2U) > period;

    return ookTime_near(mark, wide ? (2U * unit) : unit)
        && ookTime_near(pause, wide ? unit : (2U * unit));
}

bool ookKeeloq_decode(const struct ookTrain *train, struct ookMessage *m)
{
    size_t first = train->count - 1U;
    size_t run = 0;
    size_t wide = 0;
    uint32_t sum = 0;

    // Backwards from the last mark, whose pause runs into the end
    while ((first >= 3U) && (train->times[first - 2U] > -OOK_TRAIN_END_US)) {
        const int16_t pause = train->times[first - 2U];
        const int16_t mark = train->times[first - 3U];
        const uint32_t period = (uint32_t)(mark - pause);

        if ((run > 0) && !ookTime_near((int16_t)period, sum / run))
            break;
        if (!isBit(mark, pause, (run > 0) ? (sum / run) : period))
            break;
        if (((uint32_t)mark * 2U) > period)
            wide++;
        sum += period;
        run++;
        first -= 2U;
    }

    if ((run < RUN_MIN) || (wide == 0) || (wide == run))
        return false;

    const uint32_t unit = sum / run / BIT_UNITS;
    if ((unit < UNIT_MIN) || (unit > UNIT_MAX))
        return false;

    m->kind = OOK_KIND_ROLLING;
    return true;
}

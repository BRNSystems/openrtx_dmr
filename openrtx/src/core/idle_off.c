/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/idle_off.h"
#include "core/settings.h"
#include "core/utils.h"
#include <stdlib.h>

#define MINUTE_MS 60000U

/// Minutes, by enum idleOffTime.
static const uint16_t times[] = { 0, 10, 30, 60, 120, 240, 480 };

BUILD_ASSERT(ARRAY_SIZE(times) == IDLE_OFF_TIMES, everyIdleChoiceHasATime);

enum idleStep idleOff_update(struct idleWatch *watch, const uint8_t choice,
                             const bool used, const uint8_t knob,
                             const uint32_t now)
{
    // The reading of a knob nobody touches moves a little
    const bool turned = abs((int)knob - watch->knob) >= IDLE_OFF_KNOB;

    if ((choice == IDLE_OFF_NEVER) || (choice >= IDLE_OFF_TIMES) || used
        || turned) {
        watch->since = now;
        watch->knob = knob;
        return IDLE_NOTHING;
    }

    const uint32_t idle = now - watch->since;
    const uint32_t limit = times[choice] * MINUTE_MS;
    if (idle >= limit)
        return IDLE_POWER_OFF;

    return (idle >= (limit - IDLE_OFF_NOTICE_MS)) ? IDLE_NOTICE : IDLE_NOTHING;
}

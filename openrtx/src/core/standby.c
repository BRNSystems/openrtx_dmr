/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/settings.h"
#include "core/standby.h"

enum standbyStep standby_update(struct standbyWatch *watch, const bool knobOn,
                                const bool allowed, const long long now,
                                const long long limitMs)
{
    // In standby the knob is off: a change is a reading of the other kind
    if (knobOn != watch->active) {
        watch->readings = 0;
        if (watch->active && (!allowed || ((now - watch->since) >= limitMs)))
            return STANDBY_POWER_OFF;
        if (watch->active && !watch->noticed && (limitMs > STANDBY_NOTICE_MS)
            && ((now - watch->since) >= (limitMs - STANDBY_NOTICE_MS))) {
            watch->noticed = true;
            return STANDBY_NOTICE;
        }
        return STANDBY_NONE;
    }

    watch->readings++;
    if (watch->readings < STANDBY_READINGS)
        return STANDBY_NONE;

    watch->readings = 0;
    if (watch->active) {
        watch->active = false;
        return STANDBY_LEAVE;
    }

    if (!allowed)
        return STANDBY_POWER_OFF;

    watch->active = true;
    watch->noticed = false;
    watch->since = now;
    return STANDBY_ENTER;
}

bool standby_dark(struct darkWatch *watch, const bool allowed, const bool used,
                  const uint32_t now)
{
    if (!allowed || used) {
        watch->since = now;
        watch->dark = false;
    } else if ((now - watch->since) >= DARK_IDLE_MS) {
        watch->dark = true;
    }

    return watch->dark;
}

long long standby_limitMs(const uint8_t choice)
{
    static const uint8_t hours[STANDBY_TIME_NUM] = {
        [STANDBY_1H] = 1,
        [STANDBY_4H] = 4,
        [STANDBY_12H] = 12,
        [STANDBY_24H] = 24,
    };
    const uint8_t known = (choice < STANDBY_TIME_NUM) ? choice : STANDBY_1H;

    return hours[known] * 3600LL * 1000LL;
}

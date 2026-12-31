/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/theme_auto.h"
#include "core/sun.h"

#define S_PER_HOUR 3600U
#define HOURS 24U
#define ZONE_S 1800 ///< Unit of the time zone.

static bool nightByClock(const settings_t *settings, const uint32_t time)
{
    const uint32_t local =
        (uint32_t)((int64_t)time + (settings->utc_timezone * ZONE_S));
    const uint32_t hour = (local / S_PER_HOUR) % HOURS;
    const uint32_t from = settings->nightFrom;
    const uint32_t to = settings->nightTo;

    if (from <= to)
        return (hour >= from) && (hour < to);

    return (hour >= from) || (hour < to);
}

bool themeAuto_isNight(const settings_t *settings, const struct position *pos,
                       const uint32_t time)
{
    if ((settings->nightMode == NIGHT_OFF) || (time == 0))
        return false;

    if ((settings->nightMode != NIGHT_SUN) || (pos->source == POSITION_NONE))
        return nightByClock(settings, time);

    struct sunDay day;
    sun_day(time, pos->latitude, pos->longitude, SUN_HORIZON, &day);
    if (day.state != SUN_RISES)
        return day.state == SUN_STAYS_DOWN;

    return (time < day.rise) || (time >= day.set);
}

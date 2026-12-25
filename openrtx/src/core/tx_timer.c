/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tx_timer.h"
#include "core/settings.h"
#include "core/utils.h"

#define MS_PER_S 1000U

/* TX timer choices of settings_t.tx_timer, seconds; 0 is Off */
static const uint16_t limitS[TX_TIMER_CHOICES] = { 0, 30, 60, 120, 180, 300 };

/* Pre-alert choices of enum totAlert, seconds before the end */
static const uint16_t alertS[TOT_ALERTS] = { 0, 10, 30 };

uint16_t txTimer_limitS(const uint8_t index)
{
    return (index < ARRAY_SIZE(limitS)) ? limitS[index] : 0;
}

uint16_t txTimer_alertS(const uint8_t index)
{
    return (index < ARRAY_SIZE(alertS)) ? alertS[index] : 0;
}

bool txTimer_alertDue(const uint16_t limitS, const uint16_t alertS,
                      const uint32_t prevMs, const uint32_t txMs)
{
    if ((alertS == 0) || (alertS >= limitS))
        return false;

    const uint32_t atMs = (uint32_t)(limitS - alertS) * MS_PER_S;

    return (prevMs < atMs) && (txMs >= atMs);
}

uint32_t txTimer_endMs(const uint16_t limitS, const bool endTx,
                       const bool latched)
{
    if (latched) {
        const uint16_t s = (limitS != 0) ? limitS : TX_LATCH_MAX_S;
        return (uint32_t)s * MS_PER_S;
    }

    if (endTx)
        return (uint32_t)limitS * MS_PER_S;

    return 0;
}

void pttLatch_reset(struct pttLatch *l)
{
    l->pressTick = 0;
    l->latched = 0;
    l->held = 0;
    l->ignore = 0;
}

void pttLatch_cancel(struct pttLatch *l)
{
    l->latched = 0;
    l->ignore = l->held;
}

bool pttLatch_update(struct pttLatch *l, const bool ptt, const bool toggle,
                     const uint32_t now)
{
    const bool press = ptt && (l->held == 0);
    const bool release = !ptt && (l->held != 0);

    l->held = ptt;

    if (press) {
        // A press while latched only ends the latched TX
        if (l->latched) {
            l->latched = 0;
            l->ignore = 1;
            return false;
        }

        l->pressTick = now;
        return true;
    }

    if (release) {
        if (l->ignore) {
            l->ignore = 0;
            return false;
        }

        if (toggle && ((now - l->pressTick) < PTT_LATCH_SHORT_MS))
            l->latched = 1;

        return l->latched;
    }

    if (ptt)
        return l->ignore == 0;

    return l->latched;
}

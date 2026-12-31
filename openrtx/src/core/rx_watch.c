/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/rx_watch.h"
#include "core/settings.h"

static void enter(struct rxWatch *watch, const uint8_t next, const uint32_t now)
{
    watch->state = next;
    watch->since = now;
}

uint8_t rxWatch_update(struct rxWatch *watch, const bool busy,
                       const uint32_t sleepMs, const uint32_t now)
{
    const uint32_t passed = now - watch->since;

    if (busy) {
        rxWatch_wake(watch, now);
        return watch->state;
    }

    switch (watch->state) {
        case RX_WATCH_ASLEEP:
            if (passed >= sleepMs)
                enter(watch, RX_WATCH_LOOKING, now);
            break;
        case RX_WATCH_LOOKING:
            if (passed >= RX_WATCH_LOOK_MS)
                enter(watch, RX_WATCH_ASLEEP, now);
            break;
        default:
            if (passed >= RX_WATCH_HOLD_MS)
                enter(watch, RX_WATCH_ASLEEP, now);
            break;
    }

    return watch->state;
}

void rxWatch_wake(struct rxWatch *watch, const uint32_t now)
{
    enter(watch, RX_WATCH_AWAKE, now);
}

bool rxWatch_settling(const struct rxWatch *watch, const uint32_t now)
{
    return (watch->state == RX_WATCH_LOOKING)
        && ((now - watch->since) < RX_WATCH_SETTLE_MS);
}

uint32_t rxWatch_sleepMs(const uint8_t choice)
{
    static const uint16_t sleepMs[RX_SAVE_SLEEP_NUM] = {
        [RX_SAVE_200MS] = 200,
        [RX_SAVE_500MS] = 500,
        [RX_SAVE_1S] = 1000,
        [RX_SAVE_2S] = 2000,
    };

    return sleepMs[(choice < RX_SAVE_SLEEP_NUM) ? choice : RX_SAVE_200MS];
}

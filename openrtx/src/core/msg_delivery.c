/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/msg_delivery.h"
#include "core/utils.h"
#include <string.h>

/// Pause after each send, s. The last one is LAST_PAUSE_S at least.
static const uint8_t pauses[] = { 10, 20, 40, 80, 120, 120 };
#define LAST_PAUSE_S 30

static const uint8_t repeatCounts[MSG_REPEAT_NUM] = {
    [MSG_REPEAT_OFF] = 0,
    [MSG_REPEAT_2] = 2,
    [MSG_REPEAT_3] = 3,
    [MSG_REPEAT_5] = 5,
};

void msgDelivery_start(struct msgDelivery *d, const uint8_t tag,
                       const uint8_t repeat)
{
    memset(d, 0, sizeof(*d));
    d->tag = tag;
    if ((tag != 0) && (repeat < MSG_REPEAT_NUM))
        d->repeats = repeatCounts[repeat];
}

void msgDelivery_sent(struct msgDelivery *d, const long long now)
{
    // Confirmed while it was being sent again
    if ((d->tag == 0) || d->confirmed)
        return;

    if (d->due && (d->repeats != 0))
        d->repeats--;
    d->sent++;
    d->at = now;
    d->due = false;
    d->waiting = true;
}

enum msgDeliveryPoll msgDelivery_poll(struct msgDelivery *d,
                                      const long long now)
{
    if (d->waiting == false)
        return MSG_DELIVERY_IDLE;

    const uint8_t last = ARRAY_SIZE(pauses) - 1;
    const uint8_t index = (d->sent <= last) ? (d->sent - 1) : last;
    long long pause = pauses[index];
    if ((d->repeats == 0) && (pause < LAST_PAUSE_S))
        pause = LAST_PAUSE_S;

    const long long over = now - d->at - (pause * 1000);
    if (over < 0)
        return MSG_DELIVERY_IDLE;

    if ((d->repeats != 0) && (over < MSG_DELIVERY_BLOCKED_MS)) {
        d->due = true;
        return MSG_DELIVERY_IDLE;
    }

    msgDelivery_stop(d);
    return MSG_DELIVERY_OVER;
}

bool msgDelivery_confirm(struct msgDelivery *d)
{
    if ((d->tag == 0) || d->confirmed || (d->sent == 0))
        return false;

    msgDelivery_stop(d);
    d->confirmed = true;
    return true;
}

void msgDelivery_stop(struct msgDelivery *d)
{
    d->waiting = false;
    d->due = false;
}

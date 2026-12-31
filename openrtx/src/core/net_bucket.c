/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_bucket.h"

bool netBucket_take(struct netBucket *b, const uint8_t size,
                    const uint32_t period, const uint32_t now)
{
    const uint32_t back = (now - b->since) / period;

    if (back >= b->used) {
        b->used = 0;
        b->since = now;
    } else {
        b->used -= back;
        b->since += back * period;
    }

    if (b->used >= size)
        return false;
    b->used++;
    return true;
}

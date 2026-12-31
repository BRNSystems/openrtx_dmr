/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_BUCKET_H
#define NET_BUCKET_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A limit for what strangers may do: some at once, then one in a time. All
 * zero at first.
 */
struct netBucket {
    uint32_t since; ///< When the last one came back, tick in ms.
    uint8_t used;   ///< Of those at once.
};

/**
 * Take one.
 *
 * @param b: the limit.
 * @param size: how many there are at once.
 * @param period: ms after which one more may be taken.
 * @param now: tick, ms.
 * @return false if there is none left now.
 */
bool netBucket_take(struct netBucket *b, const uint8_t size,
                    const uint32_t period, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_BUCKET_H

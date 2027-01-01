/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/auto_tx.h"

#ifdef CONFIG_AUTO_TX

#include "core/state.h"
#include <pthread.h>
#include <stddef.h>
#include <string.h>
#ifdef CONFIG_FILE_TRANSFER
#include "core/xfer.h"
#endif
#ifdef CONFIG_NET_SERVICES
#include "core/net_air.h"
#endif
#ifdef CONFIG_USB_NET
#include "core/netbridge.h"
#endif

#define SLOTS 12 ///< Of a minute or an hour.
#define MINUTE_SLOT_MS 5000U
#define HOUR_SLOT_MS 300000U

/**
 * Transmissions of the last minute or hour. The slot in use is one more: the
 * full ones before it cover the whole time.
 */
struct slots {
    uint32_t last;            ///< Number of the slot in use.
    uint8_t count[SLOTS + 1]; ///< By that number, modulo.
};

static struct slots minute;
static struct slots hour;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static uint8_t *slotAt(struct slots *s, const uint32_t slot)
{
    while (s->last != slot) {
        // Longer ago than all of them: forgotten at once
        if ((slot - s->last) > SLOTS) {
            memset(s->count, 0, sizeof(s->count));
            s->last = slot;
            break;
        }
        s->last++;
        s->count[s->last % (SLOTS + 1)] = 0;
    }

    return &s->count[slot % (SLOTS + 1)];
}

static bool isBelow(struct slots *s, const uint32_t slot, const uint16_t limit)
{
    uint16_t sum = 0;

    slotAt(s, slot);
    for (size_t i = 0; i <= SLOTS; i++)
        sum += s->count[i];

    return (limit == 0) || (sum < limit);
}

static bool isLeft(const uint32_t now)
{
    static const uint8_t inMinute[AUTO_TX_MINUTES] = { 0, 2, 5, 10, 20, 30 };
    static const uint16_t inHour[AUTO_TX_HOURS] = { 0, 10, 30, 60, 120, 300 };
    const settings_t *s = &state.settings;

    return isBelow(&minute, now / MINUTE_SLOT_MS,
                   inMinute[s->autoTxMinute % AUTO_TX_MINUTES])
        && isBelow(&hour, now / HOUR_SLOT_MS,
                   inHour[s->autoTxHour % AUTO_TX_HOURS]);
}

static void add(struct slots *s, const uint32_t slot)
{
    uint8_t *count = slotAt(s, slot);

    if (*count < UINT8_MAX)
        (*count)++;
}

static void count(const uint32_t now)
{
    add(&minute, now / MINUTE_SLOT_MS);
    add(&hour, now / HOUR_SLOT_MS);
}

bool autoTx_left(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const bool left = isLeft(now);
    pthread_mutex_unlock(&mutex);

    return left;
}

void autoTx_count(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    count(now);
    pthread_mutex_unlock(&mutex);
}

bool autoTx_take(const uint32_t now)
{
    pthread_mutex_lock(&mutex);
    const bool left = isLeft(now);
    if (left)
        count(now);
    pthread_mutex_unlock(&mutex);

    return left;
}

static bool inSession(void)
{
#ifdef CONFIG_USB_NET
    if (netbridge_active())
        return true;
#endif
#ifdef CONFIG_NET_SERVICES
    if (netAir_isUp())
        return true;
#endif
#ifdef CONFIG_FILE_TRANSFER
    struct xferStatus transfer;

    xfer_status(&transfer);
    return transfer.state == FILEXFER_ACTIVE;
#else
    return false;
#endif
}

bool autoTx_takeAnswer(const uint32_t now)
{
    return inSession() || autoTx_take(now);
}

#endif // CONFIG_AUTO_TX

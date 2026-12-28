/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/scan_skip.h"
#include "core/state.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

/*
 * Both lists: slots hold the channel index + 1, 0 a free slot.
 */
static uint16_t excluded[SCAN_SKIP_SLOTS]; // Until power-off

static int findSlot(const uint16_t *slots, const uint16_t value)
{
    for (size_t i = 0; i < SCAN_SKIP_SLOTS; i++) {
        if (slots[i] == value)
            return i;
    }

    return -ENOENT;
}

static bool isListed(const uint16_t *slots, const uint16_t channel)
{
    if (channel == UINT16_MAX)
        return false;

    return findSlot(slots, channel + 1) >= 0;
}

static int setListed(uint16_t *slots, const uint16_t channel, const bool listed)
{
    if (channel == UINT16_MAX)
        return -EINVAL;

    const int slot = findSlot(slots, channel + 1);
    if (listed == false) {
        if (slot >= 0)
            slots[slot] = 0;
        return 0;
    }

    if (slot >= 0)
        return 0;

    const int free = findSlot(slots, 0);
    if (free < 0)
        return -ENOSPC;

    slots[free] = channel + 1;
    return 0;
}

bool scanSkip_get(uint16_t channel)
{
    return isListed(state.settings.scanSkip, channel);
}

int scanSkip_set(uint16_t channel, bool skip)
{
    return setListed(state.settings.scanSkip, channel, skip);
}

bool scanSkip_excluded(uint16_t channel)
{
    return isListed(excluded, channel);
}

int scanSkip_exclude(uint16_t channel, bool exclude)
{
    return setListed(excluded, channel, exclude);
}

void scanSkip_clear(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(state.settings.scanSkip); i++)
        state.settings.scanSkip[i] = 0;

    memset(excluded, 0, sizeof(excluded));
}

uint8_t scanSkip_count(void)
{
    uint8_t count = 0;

    for (size_t i = 0; i < ARRAY_SIZE(state.settings.scanSkip); i++) {
        if (state.settings.scanSkip[i] != 0)
            count++;
    }

    return count;
}

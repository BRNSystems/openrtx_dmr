/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/scan_skip.h"
#include "core/state.h"
#include "core/utils.h"
#include <errno.h>

/*
 * Settings backend: slots hold the channel index + 1, 0 a free slot.
 */

static int findSlot(const uint16_t value)
{
    for (size_t i = 0; i < ARRAY_SIZE(state.settings.scanSkip); i++) {
        if (state.settings.scanSkip[i] == value)
            return i;
    }

    return -ENOENT;
}

bool scanSkip_get(uint16_t channel)
{
    if (channel == UINT16_MAX)
        return false;

    return findSlot(channel + 1) >= 0;
}

int scanSkip_set(uint16_t channel, bool skip)
{
    if (channel == UINT16_MAX)
        return -EINVAL;

    const int slot = findSlot(channel + 1);
    if (skip == false) {
        if (slot >= 0)
            state.settings.scanSkip[slot] = 0;
        return 0;
    }

    if (slot >= 0)
        return 0;

    const int free = findSlot(0);
    if (free < 0)
        return -ENOSPC;

    state.settings.scanSkip[free] = channel + 1;
    return 0;
}

void scanSkip_clear(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(state.settings.scanSkip); i++)
        state.settings.scanSkip[i] = 0;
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

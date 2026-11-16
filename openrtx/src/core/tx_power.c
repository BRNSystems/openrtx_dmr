/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tx_power.h"

#include "hwconfig.h"

static const uint32_t POWER_MW[TX_POWER_LEVEL_COUNT] = {
    50U,   250U,   500U, 750U, 1000U, 2000U, 3000U,
#ifdef PLATFORM_MDUV3x0P
    5000U, 10000U,
#else
    4000U, 5000U,
#endif
    0U,
};

static const char *const POWER_LABEL[TX_POWER_LEVEL_COUNT] = {
    "50mW", "250mW", "500mW", "750mW", "1W", "2W", "3W",
#ifdef PLATFORM_MDUV3x0P
    "5W",   "10W",
#else
    "4W",   "5W",
#endif
    "+W-",
};

uint32_t tx_power_level_mw(const uint8_t level)
{
    return level < TX_POWER_LEVEL_COUNT ? POWER_MW[level] :
                                          POWER_MW[TX_POWER_1_W];
}

const char *tx_power_level_label(const uint8_t level)
{
    return level < TX_POWER_LEVEL_COUNT ? POWER_LABEL[level] :
                                          POWER_LABEL[TX_POWER_1_W];
}

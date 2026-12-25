/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tx_power.h"

#include "hwconfig.h"
#include "core/utils.h"

// Min has a nonzero limit, so the channel power is capped as by the others
static const uint32_t POWER_MW[TX_POWER_LEVEL_COUNT] = {
    50U,   250U,   500U, 750U, 1000U, 2000U, 3000U,
#ifdef PLATFORM_MDUV3x0P
    5000U, 10000U,
#else
    4000U, 5000U,
#endif
    0U,    25U,    10U,  5U,   1U,    1U,
};

static const char *const POWER_LABEL[TX_POWER_LEVEL_COUNT] = {
    "50mW", "250mW", "500mW", "750mW", "1W",  "2W",  "3W",
#ifdef PLATFORM_MDUV3x0P
    "5W",   "10W",
#else
    "4W",   "5W",
#endif
    "+W-",  "25mW",  "10mW",  "5mW",   "1mW", "Min",
};

/*
 * The levels as the radio lists them, lowest first; Custom APC last.
 */
static const uint8_t ORDER[] = {
    TX_POWER_MIN,     TX_POWER_1_MW,    TX_POWER_5_MW,   TX_POWER_10_MW,
    TX_POWER_25_MW,   TX_POWER_50_MW,   TX_POWER_250_MW, TX_POWER_500_MW,
    TX_POWER_750_MW,  TX_POWER_1_W,     TX_POWER_2_W,    TX_POWER_3_W,
    TX_POWER_LEVEL_7, TX_POWER_LEVEL_8, TX_POWER_CUSTOM,
};

BUILD_ASSERT(ARRAY_SIZE(ORDER) == TX_POWER_LEVEL_COUNT, everyLevelListed);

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

uint16_t tx_power_low_fraction(const uint8_t level)
{
    // Power control of the PA is far from linear near its threshold; these
    // steps are guesses, to be measured (verify on radio)
    switch (level) {
        case TX_POWER_25_MW:
            return 800U;
        case TX_POWER_10_MW:
            return 600U;
        case TX_POWER_5_MW:
            return 450U;
        case TX_POWER_1_MW:
            return 200U;
        default:
            return 0U;
    }
}

uint8_t tx_power_level_next(const uint8_t level, const bool up,
                            const bool custom)
{
    const size_t count = ARRAY_SIZE(ORDER) - (custom ? 0 : 1);
    size_t pos = 0;

    for (size_t i = 0; i < count; i++) {
        if (ORDER[i] == level)
            pos = i;
    }

    pos = up ? (pos + 1) % count : (pos + count - 1) % count;
    return ORDER[pos];
}

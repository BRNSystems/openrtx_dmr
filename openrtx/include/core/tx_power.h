/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TX_POWER_H
#define TX_POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum tx_power_level {
    TX_POWER_50_MW = 0,
    TX_POWER_250_MW,
    TX_POWER_500_MW,
    TX_POWER_750_MW,
    TX_POWER_1_W,
    TX_POWER_2_W,
    TX_POWER_3_W,
    TX_POWER_LEVEL_7,
    TX_POWER_LEVEL_8,
    TX_POWER_CUSTOM,
    TX_POWER_LEVEL_COUNT,
};

/** Return the nominal master power limit in mW for this target and level. */
uint32_t tx_power_level_mw(uint8_t level);

/** Return a short UI label for a master power level. */
const char *tx_power_level_label(uint8_t level);

#ifdef __cplusplus
}
#endif

#endif // TX_POWER_H

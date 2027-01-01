/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUTO_TX_H
#define AUTO_TX_H

#include "hwconfig.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * How often the radio transmits by itself, over all functions that do:
 * beacons, acknowledgements, answers to pings, digipeater, mesh, parrot and
 * gateway (docs/specs/auto-tx.md, settings auto_tx_minute and auto_tx_hour).
 * It only ever refuses: who asks still obeys every TX inhibit. From any
 * thread.
 */

/**
 * Setting auto_tx_minute: most transmissions in a minute.
 */
enum autoTxMinute {
    AUTO_TX_MINUTE_ANY = 0, ///< No limit.
    AUTO_TX_MINUTE_2,
    AUTO_TX_MINUTE_5,
    AUTO_TX_MINUTE_10,
    AUTO_TX_MINUTE_20,
    AUTO_TX_MINUTE_30,
    AUTO_TX_MINUTES,
};

/**
 * Setting auto_tx_hour: most transmissions in an hour.
 */
enum autoTxHour {
    AUTO_TX_HOUR_ANY = 0, ///< No limit.
    AUTO_TX_HOUR_10,
    AUTO_TX_HOUR_30,
    AUTO_TX_HOUR_60,
    AUTO_TX_HOUR_120,
    AUTO_TX_HOUR_300,
    AUTO_TX_HOURS,
};

#ifdef CONFIG_AUTO_TX
/**
 * Whether the radio may transmit once more by itself.
 *
 * @param now: tick, ms.
 * @return false with one of the limits reached.
 */
bool autoTx_left(const uint32_t now);

/**
 * Count a transmission the radio starts by itself.
 *
 * @param now: tick, ms.
 */
void autoTx_count(const uint32_t now);

/**
 * autoTx_left(), and count it if so.
 *
 * @param now: tick, ms.
 * @return true if it may be sent.
 */
bool autoTx_take(const uint32_t now);

/**
 * The same for the acknowledgement of a data packet. Those of a file being
 * transferred, of the USB network and of the services by radio are neither
 * counted nor refused: each packet there needs one, and they have an end or
 * a limit of their own.
 *
 * @param now: tick, ms.
 * @return true if it may be sent.
 */
bool autoTx_takeAnswer(const uint32_t now);
#else
static inline bool autoTx_left(const uint32_t now)
{
    (void)now;
    return true;
}

static inline void autoTx_count(const uint32_t now)
{
    (void)now;
}

static inline bool autoTx_take(const uint32_t now)
{
    (void)now;
    return true;
}

static inline bool autoTx_takeAnswer(const uint32_t now)
{
    (void)now;
    return true;
}
#endif

#ifdef __cplusplus
}
#endif

#endif // AUTO_TX_H

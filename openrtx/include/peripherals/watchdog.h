/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WATCHDOG_H
#define WATCHDOG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Hardware watchdog, on targets with CONFIG_WATCHDOG: it resets the MCU when
 * it is not kicked in time, so that a frozen radio restarts by itself and
 * keeps its trace (core/trace.h) instead of needing its battery pulled. Once
 * started it cannot be stopped; a reset stops it.
 */

/**
 * Start the watchdog.
 *
 * @param timeoutMs: time without a kick before the reset, ms.
 */
void watchdog_start(const uint32_t timeoutMs);

/**
 * Restart the watchdog's count.
 */
void watchdog_kick(void);

#ifdef __cplusplus
}
#endif

#endif // WATCHDOG_H

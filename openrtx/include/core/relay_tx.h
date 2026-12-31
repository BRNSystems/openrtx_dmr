/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RELAY_TX_H
#define RELAY_TX_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Transmissions of what the radio relays by itself: the parrot repeater
 * (core/parrot.h) and the text gateway (core/gateway.h). One place that
 * looks at the inhibits and the channel, and holds the limits of the user
 * (settings relay_time and relay_share). Host link thread only.
 */

/**
 * Whether the radio may relay now.
 *
 * @return 0; -EPERM with TX inhibited in any way, -EBUSY while the radio
 * transmits, scans, sweeps or watches two channels.
 */
int relayTx_allowed(void);

/**
 * Look at the channel. To be called again and again while something waits.
 *
 * @param now: tick, ms.
 * @return true once the channel was quiet in several looks in a row.
 */
bool relayTx_quiet(const uint32_t now);

/**
 * Take a transmission from the limits. The one that starts within 5 s is
 * counted, and ended by relayTx_run() if it has to be.
 *
 * @param ms: how long it will be.
 * @param now: tick, ms.
 * @return 0, as relayTx_allowed(), or -EAGAIN if the share of time left does
 * not hold it or core/auto_tx.h allows no more.
 */
int relayTx_claim(const uint32_t ms, const uint32_t now);

/**
 * @return true from relayTx_claim() to the end of the transmission, or until
 * it did not start in time.
 */
bool relayTx_active(void);

/**
 * @return the longest transmission the user allows, ms.
 */
uint32_t relayTx_longest(void);

/**
 * Follow the transmission: end it at the limits, and when an inhibit comes
 * up. Called every few ms, also while nothing is relayed.
 *
 * @param now: tick, ms.
 */
void relayTx_run(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // RELAY_TX_H

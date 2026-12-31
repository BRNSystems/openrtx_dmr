/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RX_WATCH_H
#define RX_WATCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Low power watch, docs/specs/standby.md: on a quiet channel the receiver
 * sleeps and looks at it briefly every now and then.
 */

#define RX_WATCH_HOLD_MS 5000 ///< Quiet this long before the receiver sleeps.
#define RX_WATCH_SETTLE_MS 30 ///< After waking, before the RSSI counts.
#define RX_WATCH_LOOK_MS 90   ///< Length of a look, the settling included.

/**
 * What the receiver does.
 */
enum rxWatchState {
    RX_WATCH_AWAKE = 0, ///< Receives.
    RX_WATCH_ASLEEP,    ///< Off.
    RX_WATCH_LOOKING,   ///< Receives for a moment, to see if it is quiet.
};

/**
 * State of the watch, all zero at power-on.
 */
struct rxWatch {
    uint32_t since; ///< Tick of the last activity or change of state, ms.
    uint8_t state;  ///< enum rxWatchState.
};

/**
 * Follow the channel.
 *
 * @param watch: state of the watch.
 * @param busy: a signal is heard, or the radio is to receive or transmit now.
 * @param sleepMs: time asleep between two looks.
 * @param now: tick, ms.
 * @return the state from now on, enum rxWatchState.
 */
uint8_t rxWatch_update(struct rxWatch *watch, const bool busy,
                       const uint32_t sleepMs, const uint32_t now);

/**
 * Receive again and start over, as after a new frequency.
 *
 * @param watch: state of the watch.
 * @param now: tick, ms.
 */
void rxWatch_wake(struct rxWatch *watch, const uint32_t now);

/**
 * @param watch: state of the watch.
 * @param now: tick, ms.
 * @return true just after waking for a look, when the RSSI is not to be used.
 */
bool rxWatch_settling(const struct rxWatch *watch, const uint32_t now);

/**
 * @param choice: enum rxSaveSleep.
 * @return the time asleep, ms.
 */
uint32_t rxWatch_sleepMs(const uint8_t choice);

#ifdef __cplusplus
}
#endif

#endif // RX_WATCH_H

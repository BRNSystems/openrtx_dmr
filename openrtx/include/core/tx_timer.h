/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TX_TIMER_H
#define TX_TIMER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Number of TX timer choices, the values of settings_t.tx_timer. */
#define TX_TIMER_CHOICES 6

/** Limit of a TX latched by the PTT toggle when the TX timer is Off, s. */
#define TX_LATCH_MAX_S 180

/** A PTT press shorter than this latches TX in toggle mode, ms. */
#define PTT_LATCH_SHORT_MS 500

/**
 * PTT toggle: a short press latches TX, a second press ends it, a long
 * press transmits while held as without the toggle.
 */
// clang-format off
struct pttLatch {
    uint32_t pressTick;     ///< Tick of the press that keyed TX.
    uint8_t latched   : 1,  ///< TX latched by a short press.
            held      : 1,  ///< PTT down at the last update.
            ignore    : 1,  ///< Press that keys nothing, until released.
            _reserved : 5;
};
// clang-format on

/**
 * Length of a TX timer choice.
 *
 * @param index: the choice, settings_t.tx_timer.
 * @return the timer, in seconds; 0 for Off.
 */
uint16_t txTimer_limitS(const uint8_t index);

/**
 * Lead of a TX timer pre-alert choice.
 *
 * @param index: the choice, enum totAlert.
 * @return seconds before the timer runs out; 0 for Off.
 */
uint16_t txTimer_alertS(const uint8_t index);

/**
 * Check whether the pre-alert falls between two readings of the TX time:
 * true once per over, at the first reading past the alert. A lead not
 * shorter than the limit gives no alert.
 *
 * @param limitS: TX timer, seconds; 0 for Off.
 * @param alertS: lead of the alert, seconds; 0 for Off.
 * @param prevMs: TX time at the previous reading, ms.
 * @param txMs: TX time now, ms.
 * @return true when the alert is due.
 */
bool txTimer_alertDue(const uint16_t limitS, const uint16_t alertS,
                      const uint32_t prevMs, const uint32_t txMs);

/**
 * TX time at which a transmission is ended.
 *
 * @param limitS: TX timer, seconds; 0 for Off.
 * @param endTx: the TX timer ends the transmission, not only shown.
 * @param latched: TX latched by the PTT toggle: always ended, at the timer
 * or at TX_LATCH_MAX_S when it is Off.
 * @return the TX time to end it at, ms; 0 for never.
 */
uint32_t txTimer_endMs(const uint16_t limitS, const bool endTx,
                       const bool latched);

/**
 * Start a PTT latch released and unlatched.
 *
 * @param l: the latch.
 */
void pttLatch_reset(struct pttLatch *l);

/**
 * Drop a latched TX, as when the TX timer ended it: a PTT still held keys
 * nothing until it is released.
 *
 * @param l: the latch.
 */
void pttLatch_cancel(struct pttLatch *l);

/**
 * Follow the PTT.
 *
 * @param l: the latch.
 * @param ptt: PTT pressed.
 * @param toggle: PTT toggle on; off, TX follows the PTT.
 * @param now: current tick, ms.
 * @return true when the transmitter is to be keyed.
 */
bool pttLatch_update(struct pttLatch *l, const bool ptt, const bool toggle,
                     const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // TX_TIMER_H

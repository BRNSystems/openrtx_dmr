/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MDC_TX_H
#define MDC_TX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The own MDC1200 ID (docs/specs/msk-id.md) as audio to transmit: a source
 * for the audio loop (core/audio_loop.h). One at a time.
 */

#define MDC_ID_DIGITS 4 ///< Digits of an ID.

/**
 * When the ID is sent, the values of settings_t.mdcTx.
 */
enum mdcTxWhen {
    MDC_TX_OFF = 0,    ///< Never.
    MDC_TX_AT_PRESS,   ///< At PTT press, before the microphone.
    MDC_TX_AT_RELEASE, ///< At PTT release, before the roger beep.
    MDC_TX_AT_BOTH,    ///< At press and at release.
    MDC_TX_NUM,
};

/**
 * Silence before the ID at PTT press, for the receivers to open: the values
 * of settings_t.mdcDelay.
 */
enum mdcDelay {
    MDC_DELAY_100MS = 0,
    MDC_DELAY_200MS,
    MDC_DELAY_400MS,
    MDC_DELAY_800MS,
    MDC_DELAY_NUM,
};

/**
 * Check whether the ID is sent at PTT press or at release.
 *
 * @param when: enum mdcTxWhen.
 * @param release: true for PTT release, false for PTT press.
 * @return true if the ID is sent then.
 */
bool mdcTx_sendsAt(const uint8_t when, const bool release);

/**
 * Prepare the ID, before the audio loop starts.
 *
 * @param id: MDC_ID_DIGITS digits, not NUL terminated, read as a hexadecimal
 * number.
 * @param release: sent at PTT release: without the delay.
 * @param delay: enum mdcDelay.
 * @return 0, -EINVAL for an ID that is not all digits or is 0, -ENOMEM.
 */
int mdcTx_start(const char *id, const bool release, const uint8_t delay);

/**
 * Source for audioLoop_startSource().
 *
 * @param samples: filled with audio at 8 kHz.
 * @param count: number of samples.
 * @return false after the end.
 */
bool mdcTx_samples(int16_t *samples, size_t count);

/**
 * Free the ID, after the audio loop stopped.
 */
void mdcTx_stop(void);

#ifdef __cplusplus
}
#endif

#endif // MDC_TX_H

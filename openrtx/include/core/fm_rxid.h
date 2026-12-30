/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_RXID_H
#define FM_RXID_H

#include <stdbool.h>
#include <stdint.h>
#include "core/selcall.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The 5-tone ID of the station heard in FM (docs/specs/selcall.md). While on
 * it keeps an audio loop on the received audio, squelch open or not, since
 * the ID starts with the carrier. When the recorder or the USB sound card
 * takes the loop it listens to theirs. For the FM OpMode, all from the rtx
 * thread.
 */

/// Time an ID stays after the signal, in ms.
#define FM_RXID_SHOW_MS 10000

/// Time without a signal after which the next one is another over, in ms.
#define FM_RXID_GAP_MS 1000

/**
 * Start, keep running or stop. Call at every step while receiving.
 *
 * @param standard: enum selcallStd, SELCALL_OFF to stop.
 * @param signal: a signal is received.
 * @param now: ms, any epoch.
 */
void fmRxId_update(const uint8_t standard, const bool signal,
                   const uint32_t now);

/**
 * Stop, before a transmission or at the end of the mode; the ID is
 * forgotten.
 */
void fmRxId_stop(void);

/**
 * @param id: filled with the ID of the station heard, NUL terminated, empty
 * if there is none.
 */
void fmRxId_get(char id[SELCALL_DIGITS + 1]);

#ifdef __cplusplus
}
#endif

#endif // FM_RXID_H

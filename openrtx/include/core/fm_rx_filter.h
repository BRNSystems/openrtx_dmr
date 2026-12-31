/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_RX_FILTER_H
#define FM_RX_FILTER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * FM voice through the MCU to the speaker, with the filters of
 * core/rx_filter.h, in place of the direct path of the radio chips
 * (docs/specs/rx-filter.md). Called from the rtx thread.
 */

/**
 * Start it, the direct path being closed.
 *
 * @return true if it runs; false if no filter is on or the audio is in use:
 * open the direct path.
 */
bool fmRxFilter_start(void);

/**
 * @return true while it plays. It ends by itself when the recorder or the
 * PC takes the audio, when nothing arrives, or when the filters are switched
 * off: stop it and open the direct path.
 */
bool fmRxFilter_running(void);

/**
 * Stop it, if it was started.
 */
void fmRxFilter_stop(void);

#ifdef __cplusplus
}
#endif

#endif // FM_RX_FILTER_H

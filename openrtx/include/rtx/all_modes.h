/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ALL_MODES_H
#define ALL_MODES_H

#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Setting rx_all in the rtx thread, docs/specs/all-modes.md: which mode the
 * radio is to receive now, core/rx_all.h, and the configuration for it.
 */

/**
 * What the OpMode in use heard.
 */
struct allModesHeard {
    bool request;     ///< A message waits to be sent.
    bool signal;      ///< Its own signal.
    uint8_t found;    ///< Mode found by OPMODE_DETECT, or OPMODE_NONE.
    uint8_t nxdnRate; ///< That of the mode found, NXDN::Rate.
};

/**
 * Follow the receiver, once per step of the rtx thread. Not while the radio is
 * away for a beacon.
 *
 * @param status: configuration in use.
 * @param heard: what the OpMode heard.
 * @return true when the configuration of the UI is to be taken again, as the
 * mode changes.
 */
bool allModes_step(const rtxStatus_t *status,
                   const struct allModesHeard *heard);

/**
 * Change a configuration of the UI to the mode to receive.
 *
 * @param status: configuration just taken.
 * @param before: mode in use until now.
 */
void allModes_configure(rtxStatus_t *status, const uint8_t before);

/**
 * Go back to the mode of the channel for at least a second, as something is
 * about to be sent.
 */
void allModes_goHome(void);

#ifdef __cplusplus
}
#endif

#endif // ALL_MODES_H

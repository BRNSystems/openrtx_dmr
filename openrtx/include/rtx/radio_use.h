/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RADIO_USE_H
#define RADIO_USE_H

#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Whether something runs for a longer time on the channel tuned, or tunes the
 * radio itself: scan, dual watch, satellites, a file transfer, a game. The
 * voice recorder aside. For the rtx thread, which would go elsewhere.
 *
 * @param status: the configuration in use.
 * @return true while the radio is to stay.
 */
bool radioUse_isBusy(const rtxStatus_t *status);

#ifdef __cplusplus
}
#endif

#endif // RADIO_USE_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BEACON_CHANNEL_H
#define BEACON_CHANNEL_H

#include "core/aprs_beacon.h"
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The APRS frequency of the settings, for beacons from other modes,
 * docs/specs/aprs-beacons.md. rtx thread, but for beaconChannel_hold().
 */

/**
 * What keeps a beacon from going out, the plan, the position and the channel
 * aside: in the APRS mode on its own channel, in others on the APRS frequency.
 *
 * @param status: the configuration in use.
 * @return enum aprsBeaconHold.
 */
uint8_t beaconChannel_hold(const rtxStatus_t *status);

/**
 * Turn a configuration into that of the APRS frequency.
 *
 * @param status: changed; its inhibits and what the messages left stay.
 */
void beaconChannel_tune(rtxStatus_t *status);

#ifdef __cplusplus
}
#endif

#endif // BEACON_CHANNEL_H

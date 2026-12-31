/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_GPS_INFO_H
#define DMR_GPS_INFO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Position of the talker in the embedded signalling of a DMR voice call: the
 * GPS Info link control, ETSI TS 102 361-2 V2.4.1 7.1.1.3
 * (docs/specs/dmr-extras.md).
 */

#define DMR_GPS_INFO_LC_BYTES 9 ///< FLCO, FID and 7 octets of data.

/**
 * A talker's position.
 */
struct dmrGpsInfo {
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
};

/**
 * Read a received link control.
 *
 * @param lc: DMR_GPS_INFO_LC_BYTES octets, the FLCO first.
 * @param info: filled with the position.
 * @return true if it is a GPS Info one that carries a position.
 */
bool dmrGpsInfo_decode(const uint8_t *lc, struct dmrGpsInfo *info);

/**
 * Build the link control of a position, its error not known.
 *
 * @param info: the position.
 * @param lc: destination, DMR_GPS_INFO_LC_BYTES.
 */
void dmrGpsInfo_encode(const struct dmrGpsInfo *info, uint8_t *lc);

#ifdef __cplusplus
}
#endif

#endif // DMR_GPS_INFO_H

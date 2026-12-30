/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_PACK_H
#define NET_PACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/data/dmr_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * IP packets made shorter for a link without DMR data headers, as M17: short
 * UDP headers and compressed contents, docs/specs/ip-over-m17.md. Of our own.
 */

#define NET_PACK_HEADER 9                             ///< Bytes in front.
#define NET_PACK_MAX (NET_PACK_HEADER + DMR_DATA_MTU) ///< Longest result.

/**
 * Make a packet shorter.
 *
 * @param pkt: IP packet to send, its IDs set. Changed if the result is used.
 * @param mode: enum dmrUdpCompress, which UDP headers may be compressed.
 * @param out: NET_PACK_MAX bytes for the result.
 * @return its length, or 0 if it is not shorter: pkt is as it was.
 */
size_t netPack_make(struct dmrDataPacket *pkt, const uint8_t mode,
                    uint8_t *out);

/**
 * Get the IP packet back.
 *
 * @param pkt: filled.
 * @param in: what was received.
 * @param len: its length.
 * @return false if it is not of this kind, or damaged.
 */
bool netPack_read(struct dmrDataPacket *pkt, const uint8_t *in,
                  const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NET_PACK_H

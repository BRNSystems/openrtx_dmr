/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_UDP_H
#define DMR_UDP_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UDP datagrams in IPv4 packets, carried as DMR data packets of the IP
 * service access point, the way Motorola radios and BrandMeister exchange
 * them: radio N has the address 12.N. Uncompressed headers only.
 */

#define DMR_UDP_HEADER_BYTES 28 ///< IPv4 and UDP headers.

/**
 * Most payload a datagram carries in one DMR data packet.
 */
#define DMR_UDP_PAYLOAD_MAX (DMR_DATA_MTU - DMR_UDP_HEADER_BYTES)

/**
 * Turn a payload into a datagram from radio src to radio dst: the payload is
 * already in place, DMR_UDP_HEADER_BYTES into pkt->data, and the headers go
 * in front of it.
 *
 * @param pkt: packet, its addresses, SAP and length set.
 * @param payloadLen: payload length, up to DMR_UDP_PAYLOAD_MAX.
 * @param src: source DMR ID.
 * @param dst: destination DMR ID.
 * @param port: UDP source and destination port.
 * @param ipId: IPv4 identification field.
 */
void dmrUdp_wrap(struct dmrDataPacket *pkt, const size_t payloadLen,
                 const uint32_t src, const uint32_t dst, const uint16_t port,
                 const uint16_t ipId);

/**
 * Find the UDP datagram of a received packet.
 *
 * @param pkt: received packet.
 * @param port: filled with the destination port.
 * @param payload: filled with the start of the payload, in pkt->data.
 * @param len: filled with the payload length.
 * @return true if the packet is a UDP datagram in IPv4.
 */
bool dmrUdp_unwrap(const struct dmrDataPacket *pkt, uint16_t *port,
                   const uint8_t **payload, size_t *len);

#ifdef __cplusplus
}
#endif

#endif // DMR_UDP_H

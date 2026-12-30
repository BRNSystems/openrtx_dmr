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
 * them: radio N has the address 12.N. Compressed headers are for the PC's
 * packets only, and undone on reception.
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
 * As dmrUdp_wrap(), but to a talkgroup: group N has the address 225.N.
 */
void dmrUdp_wrapGroup(struct dmrDataPacket *pkt, const size_t payloadLen,
                      const uint32_t src, const uint32_t group,
                      const uint16_t port, const uint16_t ipId);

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

/**
 * Fill a packet from an IPv4 packet received without a DMR data header, as
 * over M17: the IDs come from its addresses, 12.N of radios and 225.N of
 * talkgroups.
 *
 * @param pkt: filled.
 * @param ip: the IPv4 packet; it may be pkt->data.
 * @param len: its length.
 * @return false if it is not whole, too long, or not between radios.
 */
bool dmrUdp_readIp(struct dmrDataPacket *pkt, const uint8_t *ip,
                   const size_t len);

/**
 * Which datagrams of the PC go with a compressed header, setting
 * dmr_udp_compress.
 */
enum dmrUdpCompress {
    DMR_UDP_COMPRESS_OFF = 0, ///< None.
    DMR_UDP_COMPRESS_AUTO,    ///< Not those of the DMR services, 4000-4099.
    DMR_UDP_COMPRESS_ALL,     ///< All that can be.
    DMR_UDP_COMPRESS_NUM,
};

/**
 * Compress the headers of a datagram to a radio (ETSI TS 102 361-3, 7.2):
 * 5 to 9 bytes instead of 28. Only when the receiver can rebuild them, so
 * not with IP options, fragments or addresses that are not those of the IDs.
 *
 * @param pkt: packet to send, its IDs set; becomes one of the UDP/IP header
 * compression service.
 * @param mode: enum dmrUdpCompress.
 * @return true if it was compressed; else it is unchanged.
 */
bool dmrUdp_compress(struct dmrDataPacket *pkt, const uint8_t mode);

/**
 * Give a received packet with a compressed header its full headers back.
 *
 * @param pkt: received packet; becomes one of the IP service.
 * @return true if it was expanded; else it is unchanged: another service, a
 * header that is not defined, or too long with full headers.
 */
bool dmrUdp_expand(struct dmrDataPacket *pkt);

#ifdef __cplusplus
}
#endif

#endif // DMR_UDP_H

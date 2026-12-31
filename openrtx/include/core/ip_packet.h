/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IP_PACKET_H
#define IP_PACKET_H

#include "protocols/data/dmr_data.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * IPv4 packets (RFC 791) from radio to radio, with a header without options,
 * and UDP (RFC 768) in them. The payload is written in its place first.
 */

#define IP_PACKET_HEADER 20
#define IP_PACKET_UDP_HEADER 8
#define IP_PACKET_PROTO 9 ///< Offset of the protocol.
#define IP_PACKET_SRC 12  ///< Offset of the address of the sender.

enum ipProtocol {
    IP_PROTO_ICMP = 1,
    IP_PROTO_TCP = 6,
    IP_PROTO_UDP = 17,
};

/**
 * Complete a packet whose payload is in place, after the header.
 *
 * @param pkt: the packet.
 * @param src: DMR ID of the sender.
 * @param dst: IP address it goes to.
 * @param protocol: enum ipProtocol.
 * @param len: bytes of the payload.
 */
void ipPacket_finish(struct dmrDataPacket *pkt, const uint32_t src,
                     const uint32_t dst, const uint8_t protocol,
                     const size_t len);

/**
 * Complete a UDP datagram whose payload is in place, after both headers.
 *
 * @param pkt: the packet.
 * @param src: DMR ID of the sender.
 * @param dst: IP address it goes to.
 * @param dstPort: port it goes to.
 * @param srcPort: port of the sender.
 * @param len: bytes of the payload.
 */
void ipPacket_finishUdp(struct dmrDataPacket *pkt, const uint32_t src,
                        const uint32_t dst, const uint16_t dstPort,
                        const uint16_t srcPort, const size_t len);

/**
 * Check a packet received: whole, in one piece, and from the station that
 * sent it. A gateway that speaks for others is not known.
 *
 * @param pkt: the packet.
 * @param own: DMR ID it has to go to.
 * @return its length without padding, 0 if it is not right.
 */
size_t ipPacket_length(const struct dmrDataPacket *pkt, const uint32_t own);

/**
 * Check the UDP datagram in a packet that ipPacket_length() found right.
 *
 * @param ip: the packet.
 * @param size: its length.
 * @param data: set to the payload.
 * @return bytes of the payload, or -EBADMSG.
 */
int ipPacket_udp(const uint8_t *ip, const size_t size, const uint8_t **data);

#ifdef __cplusplus
}
#endif

#endif // IP_PACKET_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_ICMP_H
#define DMR_ICMP_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ICMP echo (ping, RFC 792) in IPv4 packets, carried as DMR data packets of
 * the IP service access point: radio N has the address 12.N.
 */

#define DMR_ICMP_HEADER_BYTES 28 ///< IPv4 and ICMP headers.

/**
 * Most data a ping carries in one DMR data packet.
 */
#define DMR_ICMP_DATA_MAX (DMR_DATA_MTU - DMR_ICMP_HEADER_BYTES)

/**
 * ICMP message types used.
 */
enum dmrIcmpType {
    DMR_ICMP_ECHO_REPLY = 0,
    DMR_ICMP_UNREACHABLE = 3,
    DMR_ICMP_ECHO = 8,
    DMR_ICMP_TIME_EXCEEDED = 11,
};

/**
 * An echo message received.
 */
struct dmrEcho {
    uint8_t type; ///< enum dmrIcmpType.
    uint16_t id;
    uint16_t seq;
};

/**
 * Build an echo request.
 *
 * @param pkt: packet, filled.
 * @param src: own DMR ID.
 * @param dst: DMR ID of the other radio.
 * @param echo: identifier and sequence number.
 * @param dataLen: bytes of data, up to DMR_ICMP_DATA_MAX.
 */
void dmrIcmp_request(struct dmrDataPacket *pkt, const uint32_t src,
                     const uint32_t dst, const struct dmrEcho *echo,
                     const size_t dataLen);

/**
 * Read an echo request or reply between two radios.
 *
 * @param pkt: received packet.
 * @param echo: filled.
 * @return true if the packet is one, whole and with right checksums.
 */
bool dmrIcmp_parse(const struct dmrDataPacket *pkt, struct dmrEcho *echo);

/**
 * Read an error about an echo request of ours, from any radio on its way.
 *
 * @param pkt: received packet.
 * @param station: set to the DMR ID the request went to.
 * @param echo: filled from the request, but for type: that of the error.
 * @return true if the packet is such an error, with right checksums and
 * enough of the request to tell which it was.
 */
bool dmrIcmp_parseError(const struct dmrDataPacket *pkt, uint32_t *station,
                        struct dmrEcho *echo);

/**
 * Turn a request that dmrIcmp_parse() accepted into its reply, with the same
 * data.
 *
 * @param pkt: the request, becomes the reply.
 */
void dmrIcmp_reply(struct dmrDataPacket *pkt);

#ifdef __cplusplus
}
#endif

#endif // DMR_ICMP_H

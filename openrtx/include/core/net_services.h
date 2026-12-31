/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_SERVICES_H
#define NET_SERVICES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the radio itself answers on its networks, docs/specs/net-services.md:
 * a table of services by port, whatever link the packets come from. The
 * link's thread hands over the packets and polls for those to send; the host
 * link thread runs what needs files and commands. The memory is on the heap
 * while the services are on and there is a link.
 */

#define NET_SERVICES_UDP_MAX 472 ///< Longest UDP answer.

/**
 * @return a random number no one can predict. From any thread.
 */
uint32_t netServices_random(void);

/**
 * Link thread: a UDP datagram to the radio's own address, from a single
 * station.
 *
 * @param srcPort: port of the sender.
 * @param port: port of the radio.
 * @param data: the payload.
 * @param len: its length.
 * @param out: NET_SERVICES_UDP_MAX bytes for the payload of an answer.
 * @return bytes of the answer, 0 for none, or -ECONNREFUSED if nothing
 * listens on the port.
 */
int netServices_udp(const uint16_t srcPort, const uint16_t port,
                    const uint8_t *data, const size_t len, uint8_t *out);

/**
 * Link thread: a TCP segment to the radio's own address, from a single
 * station.
 *
 * @param srcIp: the sender.
 * @param seg: the segment.
 * @param len: its length.
 * @param now: tick, ms.
 * @param out: TCP_SEGMENT_MAX bytes for a segment to send back.
 * @return its bytes, 0 for none.
 */
size_t netServices_tcp(const uint32_t srcIp, const uint8_t *seg,
                       const size_t len, const uint32_t now, uint8_t *out);

/**
 * Link thread: the next TCP segment to send; to be called until there is
 * none, every few ms.
 *
 * @param now: tick, ms.
 * @param out: TCP_SEGMENT_MAX bytes for the segment.
 * @param dstIp: set to where it goes.
 * @return bytes of the segment, 0 for none.
 */
size_t netServices_poll(const uint32_t now, uint8_t *out, uint32_t *dstIp);

/**
 * Host link thread: get or free the memory, and let the services that need
 * files and commands go on by a step. To be called every few ms.
 *
 * @param link: there is a network to serve.
 * @param now: tick, ms.
 * @return true if there is more to do at once.
 */
bool netServices_run(const bool link, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_SERVICES_H

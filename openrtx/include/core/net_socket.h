/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_SOCKET_H
#define NET_SOCKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/datatypes.h"
#include "core/net_services.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The radio's own connection to somebody else, docs/specs/net-clients.md: a
 * TCP connection or UDP datagrams, one at a time, through the PC on USB
 * Network or by radio over DMR and M17 data. Names are looked up first. The
 * browser, the terminal, IRC and the host link use it. The thread of the
 * network calls the functions of the link; the others may be called from any
 * thread. The memory is on the heap while it is open.
 *
 * By radio everything it does is transmitted: it is opened by the user only.
 */

#define NET_SOCKET_HOST_MAX 63 ///< Longest host.
#define NET_SOCKET_BLOCK 460   ///< Most bytes taken or given at once.

/**
 * How far it is.
 */
enum netSocketState {
    NET_SOCKET_IDLE = 0,  ///< Nothing asked for yet.
    NET_SOCKET_RESOLVING, ///< The name is being looked up.
    NET_SOCKET_CONNECTING,
    NET_SOCKET_OPEN,
    NET_SOCKET_DONE,   ///< The other side has closed: only reading.
    NET_SOCKET_FAILED, ///< See error.
};

/**
 * What it carries.
 */
enum netSocketKind {
    NET_SOCKET_TCP = 0,
    NET_SOCKET_UDP,
};

/**
 * State for who uses it.
 */
struct netSocketStatus {
    uint32_t ip;   ///< The other end, on the network it is on; 0: not known.
    int16_t error; ///< Negative errno value, 0 for none.
    uint8_t state; ///< enum netSocketState.
    uint8_t link;  ///< enum netLink.
    bool canWrite; ///< netSocket_write() would take something.
    bool unread;   ///< There is something to read.
    bool limited;  ///< Waits: the share of time on the air is used up.
};

/**
 * Get the memory, without connecting.
 *
 * @param link: NET_LINK_USB or NET_LINK_AIR.
 * @return 0, -EBUSY if it is open already, -ENETDOWN if USB Network is off
 * or, by radio, on, -ENOMEM, or as dmrNet_check() by radio.
 */
int netSocket_open(const uint8_t link);

/**
 * Close it and free the memory; the other end is told, if it was open. Safe
 * when closed.
 */
void netSocket_close(void);

/**
 * Connect. An older connection ends. The host is an address, a name for the
 * DNS server or, by radio, a DMR ID.
 *
 * @param host: the host.
 * @param port: the port.
 * @param kind: enum netSocketKind.
 * @return 0, -EINVAL for what is no host, -EHOSTUNREACH for an address that
 * is not on this network, -EDESTADDRREQ for a name without a DNS server, or
 * -EBADF if it is not open.
 */
int netSocket_connect(const char *host, const uint16_t port,
                      const uint8_t kind);

/**
 * End the connection at once and stay open for another.
 */
void netSocket_disconnect(void);

/**
 * Send bytes: a part of the stream, or a datagram.
 *
 * @param data: the bytes.
 * @param len: their number.
 * @return how many were taken, 0 while older ones are on their way, or
 * -ENOTCONN.
 */
int netSocket_write(const void *data, const size_t len);

/**
 * Take received bytes.
 *
 * @param buf: where to.
 * @param size: its size.
 * @return their number, 0 for none.
 */
size_t netSocket_read(void *buf, const size_t size);

/**
 * @param status: filled.
 */
void netSocket_status(struct netSocketStatus *status);

/**
 * What a failure is, for the user.
 *
 * @param error: negative errno value.
 * @return a few words.
 */
const char *netSocket_problem(const int error);

/*
 * The link
 */

/**
 * A packet to send, of which only the payload of IP is made here.
 */
struct netSocketPacket {
    uint32_t dst;     ///< Where to.
    freq_t freq;      ///< TX frequency of the user's channel, by radio.
    uint16_t srcPort; ///< With UDP, as dstPort.
    uint16_t dstPort;
    bool udp;         ///< The bytes are a datagram's payload, else a segment.
};

/**
 * @param link: enum netLink.
 * @return true if there is a connection, or one is wanted, on this link.
 */
bool netSocket_uses(const uint8_t link);

/**
 * A TCP segment came to the radio's own address.
 *
 * @param srcIp: the sender.
 * @param seg: the segment.
 * @param len: its length.
 * @param now: tick, ms.
 * @return true if it was for here, false if it is for others.
 */
bool netSocket_tcp(const uint32_t srcIp, const uint8_t *seg, const size_t len,
                   const uint32_t now);

/**
 * A datagram came to the radio's own address.
 *
 * @param srcIp: the sender.
 * @param srcPort: its port.
 * @param dstPort: own port.
 * @param data: the payload.
 * @param len: its length.
 * @return true if it was for here.
 */
bool netSocket_udp(const uint32_t srcIp, const uint16_t srcPort,
                   const uint16_t dstPort, const uint8_t *data,
                   const size_t len);

/**
 * The next packet to send; to be called until there is none, every few ms.
 *
 * @param link: enum netLink of the caller: nothing for another one.
 * @param now: tick, ms.
 * @param out: TCP_SEGMENT_MAX bytes for the payload.
 * @param packet: filled.
 * @return bytes of the payload, 0 for none.
 */
size_t netSocket_poll(const uint8_t link, const uint32_t now, uint8_t *out,
                      struct netSocketPacket *packet);

/**
 * The network stood still, as tcp_pause().
 *
 * @param ms: how long.
 */
void netSocket_pause(const uint32_t ms);

/**
 * By radio: whether the last packet was held back by the share of time.
 *
 * @param limited: it was.
 */
void netSocket_limited(const bool limited);

/**
 * The link is gone: a connection on it fails.
 *
 * @param link: enum netLink.
 * @param error: why, a negative errno value.
 */
void netSocket_linkDown(const uint8_t link, const int error);

#ifdef __cplusplus
}
#endif

#endif // NET_SOCKET_H

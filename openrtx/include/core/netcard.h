/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NETCARD_H
#define NETCARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The network a PC sees when the radio is a USB network card, see
 * docs/specs/ip-over-dmr.md: Ethernet frames in, and either an answer of the
 * radio itself (ARP, DHCP, ICMP), a packet for a service of the radio
 * (core/net_services.h), or an IP packet for another radio. Radio N has the
 * address 12.N, the PC that of the own ID and the radio itself 12.255.255.1,
 * which is no valid ID, or others at the cable (core/net_address.h, to be
 * set first). Hardware agnostic; nothing here transmits.
 */

#define NETCARD_FRAME_MAX 1514     ///< Bytes of an Ethernet frame.
#define NETCARD_MTU 500            ///< Bytes of an IP packet, as DMR data.
#define NETCARD_MAC_BYTES 6
#define NETCARD_UDP_OFFSET 42      ///< Payload of a UDP frame we send.
#define NETCARD_TCP_OFFSET 34      ///< Segment in a TCP frame we send.
#define NETCARD_HOSTLINK_PORT 4007 ///< UDP port of the host link.
#define NETCARD_ERRORS 10          ///< ICMP errors to the PC a second.
#define NETCARD_RADIO_IP 0x0CFFFF01U ///< 12.255.255.1, the radio itself.
#define NETCARD_IP(id) (0x0C000000U | (id)) ///< Address of a DMR ID.
#define NETCARD_ID_MAX 16776415U   ///< Highest ID of a single radio.

/**
 * What to do with a frame of the PC.
 */
enum netcardAction {
    NETCARD_DROP = 0, ///< Nothing.
    NETCARD_REPLY,    ///< Send the answer, a frame, to the PC.
    NETCARD_SEND,     ///< Transmit data, an IP packet, to radio dst: in
                      ///< fragments when it is longer than NETCARD_MTU, and
                      ///< with the addresses of the air.
    NETCARD_UDP,      ///< data came for a UDP port of the radio.
    NETCARD_TCP,      ///< data is a TCP segment for the radio.
};

/**
 * Reasons for not sending a packet, as ICMP codes (RFC 792, RFC 1812).
 */
enum netcardRefusal {
    NETCARD_HOST_UNREACHABLE = 1, ///< The radio did not answer.
    NETCARD_NO_PROTOCOL = 2,      ///< Not one of the radio's.
    NETCARD_NO_PORT = 3,          ///< Nothing listens there.
    NETCARD_TOO_BIG = 4,          ///< Longer than NETCARD_MTU.
    NETCARD_PROHIBITED = 13,      ///< Transmitting is not allowed.
};

/**
 * State of the network card.
 */
struct netcard {
    uint32_t ownId;                   ///< Own DMR ID, 0 if there is none.
    uint32_t errorTime;               ///< Start of the second, below.
    uint16_t ipId;                    ///< IPv4 identification, next packet.
    uint8_t errors;                   ///< ICMP errors sent this second.
    uint8_t radioMac[NETCARD_MAC_BYTES];
    uint8_t pcMac[NETCARD_MAC_BYTES]; ///< From the last frame of the PC.
};

/**
 * A frame of the PC, taken apart.
 */
struct netcardResult {
    enum netcardAction action;
    const uint8_t *data; ///< Inside the frame.
    size_t len;          ///< Bytes of data, or of the answer.
    uint32_t dst;        ///< Destination ID.
    const uint8_t *packet; ///< With NETCARD_UDP, the IP packet around it.
    size_t packetLen;
    uint32_t srcIp;      ///< Sender of NETCARD_UDP and NETCARD_TCP.
    uint16_t srcPort;    ///< With NETCARD_UDP, as dstPort.
    uint16_t dstPort;
    bool fromPc;         ///< The sender is the PC, not a network behind it.
};

/**
 * Set up.
 *
 * @param net: state.
 * @param ownId: own DMR ID, 0 if there is none: nothing is sent then.
 * @param radioMac: address of the radio's end of the cable.
 */
void netcard_init(struct netcard *net, const uint32_t ownId,
                  const uint8_t *radioMac);

/**
 * Tell the time: ICMP errors are limited to NETCARD_ERRORS a second
 * (RFC 1812, 4.3.2.8).
 *
 * @param net: state.
 * @param now: tick, ms.
 */
void netcard_tick(struct netcard *net, const uint32_t now);

/**
 * Take a frame of the PC.
 *
 * @param net: state.
 * @param frame: the frame.
 * @param len: its length.
 * @param answer: NETCARD_FRAME_MAX bytes for an answer, not in frame.
 * @return what to do with it.
 */
struct netcardResult netcard_fromPc(struct netcard *net, const uint8_t *frame,
                                    const size_t len, uint8_t *answer);

/**
 * Fragment of an IP packet to send (RFC 791, 3.2). Computers do not always
 * keep to our MTU: Linux with IPv6 on goes no lower than 1280 bytes, and
 * after an ICMP message no lower than 552.
 *
 * @param packet: a packet given with NETCARD_SEND.
 * @param len: its length.
 * @param index: number of the fragment, from 0. A packet that fits is its
 * own fragment 0.
 * @param out: NETCARD_MTU bytes for the fragment, NULL to only count.
 * @return bytes of the fragment, its time to live one less, as the radio is
 * a router (RFC 1812, 5.3.1); 0 after the last one.
 */
size_t netcard_fragment(const uint8_t *packet, const size_t len,
                        const size_t index, uint8_t *out);

/**
 * Tell the PC that a packet of it was not sent.
 *
 * @param net: state.
 * @param packet: the IP packet.
 * @param len: its length.
 * @param why: the reason.
 * @param out: NETCARD_FRAME_MAX bytes for the frame.
 * @return bytes of the frame, 0 if there is none to send.
 */
size_t netcard_refuse(struct netcard *net, const uint8_t *packet,
                      const size_t len, const enum netcardRefusal why,
                      uint8_t *out);

/**
 * Make a frame of an IP packet received from a radio.
 *
 * @param net: state.
 * @param packet: the IP packet.
 * @param len: its length.
 * @param out: NETCARD_FRAME_MAX bytes for the frame.
 * @return bytes of the frame, 0 if it is no IPv4 packet from a radio.
 */
size_t netcard_fromRadio(struct netcard *net, const uint8_t *packet,
                         const size_t len, uint8_t *out);

/**
 * Make a frame of a UDP datagram from the radio itself.
 *
 * @param net: state.
 * @param out: the frame, its payload in place at NETCARD_UDP_OFFSET.
 * @param dstIp: where it goes.
 * @param dstPort: port there.
 * @param srcPort: own port.
 * @param len: bytes of the payload.
 * @return bytes of the frame.
 */
size_t netcard_udp(struct netcard *net, uint8_t *out, const uint32_t dstIp,
                   const uint16_t dstPort, const uint16_t srcPort,
                   const size_t len);

/**
 * Make a frame of a TCP segment from the radio itself.
 *
 * @param net: state.
 * @param out: the frame, the segment in place at NETCARD_TCP_OFFSET.
 * @param dstIp: where it goes.
 * @param len: bytes of the segment.
 * @return bytes of the frame, 0 for an empty segment.
 */
size_t netcard_tcp(struct netcard *net, uint8_t *out, const uint32_t dstIp,
                   const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NETCARD_H

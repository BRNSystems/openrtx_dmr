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
 * radio itself (ARP, DHCP, ping), a host link frame, or an IP packet for
 * another radio. Radio N has the address 12.N, the PC that of the own ID,
 * and the radio itself 12.255.255.1, which is no valid ID. Hardware
 * agnostic; nothing here transmits.
 */

#define NETCARD_FRAME_MAX 1514     ///< Bytes of an Ethernet frame.
#define NETCARD_MTU 500            ///< Bytes of an IP packet, as DMR data.
#define NETCARD_MAC_BYTES 6
#define NETCARD_UDP_OFFSET 42      ///< Payload of a UDP frame we send.
#define NETCARD_HOSTLINK_PORT 4007 ///< UDP port of the host link.
#define NETCARD_ID_MAX 16776415U   ///< Highest ID of a single radio.

/**
 * What to do with a frame of the PC.
 */
enum netcardAction {
    NETCARD_DROP = 0, ///< Nothing.
    NETCARD_REPLY,    ///< Send the answer, a frame, to the PC.
    NETCARD_SEND,     ///< Transmit data, an IP packet, to radio dst: in
                      ///< fragments when it is longer than NETCARD_MTU.
    NETCARD_HOSTLINK, ///< data is for the host link.
};

/**
 * Reasons for not sending a packet, as ICMP codes (RFC 792, RFC 1812).
 */
enum netcardRefusal {
    NETCARD_HOST_UNREACHABLE = 1, ///< The radio did not answer.
    NETCARD_TOO_BIG = 4,          ///< Longer than NETCARD_MTU.
    NETCARD_PROHIBITED = 13,      ///< Transmitting is not allowed.
};

/**
 * State of the network card.
 */
struct netcard {
    uint32_t ownId;                   ///< Own DMR ID, 0 if there is none.
    uint32_t hostlinkIp;              ///< Last PC program on the host link.
    uint16_t hostlinkPort;            ///< Its port, 0 before the first.
    uint16_t ipId;                    ///< IPv4 identification, next packet.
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
 * @return bytes of the fragment, 0 after the last one.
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
 * Make a frame of host link data for the program heard last.
 *
 * @param net: state.
 * @param out: the frame, its payload in place at NETCARD_UDP_OFFSET.
 * @param len: bytes of the payload.
 * @return bytes of the frame, 0 if no program was heard.
 */
size_t netcard_hostlink(struct netcard *net, uint8_t *out, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NETCARD_H

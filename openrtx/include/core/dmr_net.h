/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_NET_H
#define DMR_NET_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Network tools of the radio itself over DMR data and M17 packets,
 * docs/specs/net-tools.md: ping another station, list the packets heard, and
 * answer pings (setting dmr_ping_reply). The UI thread opens and polls, the rtx
 * thread takes the packets to send and hands over those received.
 */

#define DMR_NET_HEARD 4          ///< Packets kept.
#define DMR_NET_TIMEOUT_MS 10000 ///< Without an answer a ping is lost.
#define DMR_NET_INTERVAL_MS 1000 ///< From a result to the next ping.

/**
 * How a series of pings stands.
 */
enum dmrPingState {
    DMR_PING_IDLE = 0, ///< None yet.
    DMR_PING_WAITING,  ///< For a quiet channel.
    DMR_PING_SENT,     ///< For the answer.
    DMR_PING_PAUSE,    ///< Before the next one.
    DMR_PING_DONE,     ///< All sent, or stopped: error tells.
};

/**
 * Why there was no answer to a ping.
 */
enum dmrPingLoss {
    DMR_PING_SILENCE = 0,  ///< Nothing came.
    DMR_PING_UNREACHABLE,  ///< A radio on the way says so.
    DMR_PING_TIME_EXCEEDED, ///< Too many radios on the way.
};

/**
 * Results of a series of pings.
 */
struct dmrPingStatus {
    uint32_t station; ///< DMR ID.
    uint32_t lastMs;  ///< Time of the last answer, 0 if it was lost.
    uint32_t minMs;
    uint32_t maxMs;
    uint32_t sumMs; ///< Of all answers.
    uint16_t count; ///< Pings asked for.
    uint16_t sent;
    uint16_t answers;
    uint16_t lost;
    int16_t error; ///< 0, or why it ended early.
    uint8_t state; ///< enum dmrPingState.
    uint8_t loss;  ///< enum dmrPingLoss, of the last one lost.
};

/**
 * A packet heard, to whomever.
 */
struct dmrHeard {
    uint32_t src;
    uint32_t dst;
    uint16_t len;
    uint16_t port;    ///< Destination port of UDP or TCP, else 0.
    uint8_t sap;      ///< enum dmrSap.
    uint8_t protocol; ///< Of IPv4, else 0.
    uint8_t type;     ///< ICMP message type.
    bool group;       ///< dst is a talkgroup.
};

/**
 * Read a station typed by the user: a DMR ID, or an address 12.a.b.c.
 *
 * @param text: the text.
 * @return DMR ID, 0 if it is not a station.
 */
uint32_t dmrNet_station(const char *text);

/**
 * Start listening, with an empty list and no results.
 *
 * @return 0, or -ENOMEM.
 */
int dmrNet_open(void);

/**
 * Stop, and free the memory. Safe when closed.
 */
void dmrNet_close(void);

/**
 * Whether this radio can ping now.
 *
 * @return 0, -ENOTSUP in a mode without IP, -EADDRNOTAVAIL without an own
 * DMR ID, or -EPERM if it may not transmit.
 */
int dmrNet_check(void);

/**
 * Ping a station.
 *
 * @param station: DMR ID.
 * @param count: number of pings.
 * @param size: bytes of data, up to DMR_ICMP_DATA_MAX.
 * @param now: current time in ms.
 * @return 0, -EINVAL, or as dmrNet_check().
 */
int dmrNet_ping(const uint32_t station, const uint16_t count, const size_t size,
                const uint32_t now);

/**
 * Stop pinging; the results stay.
 */
void dmrNet_stop(void);

/**
 * @param status: filled with the results.
 */
void dmrNet_status(struct dmrPingStatus *status);

/**
 * @param heard: DMR_NET_HEARD entries, filled from the newest on.
 * @return number of packets in it.
 */
size_t dmrNet_heard(struct dmrHeard *heard);

/**
 * UI thread: time goes on. Also while closed, for the answers.
 *
 * @param now: current time in ms.
 * @return true if there is something new to show.
 */
bool dmrNet_poll(const uint32_t now);

/**
 * rtx thread: take a packet to send.
 *
 * @param pkt: filled.
 * @param ownId: own DMR ID.
 * @param now: current time in ms.
 * @return true if there is one.
 */
bool dmrNet_takeTx(struct dmrDataPacket *pkt, const uint32_t ownId,
                   const uint32_t now);

/**
 * rtx thread: a received packet, with full headers.
 *
 * @param pkt: the packet.
 * @param ownId: own DMR ID.
 * @param now: current time in ms.
 */
void dmrNet_rx(const struct dmrDataPacket *pkt, const uint32_t ownId,
               const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // DMR_NET_H

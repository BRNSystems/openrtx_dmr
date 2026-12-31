/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_AIR_H
#define NET_AIR_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The services of the radio (core/net_services.h) over DMR data and M17
 * packets, docs/specs/net-services.md, By radio. It answers single packets
 * to the own DMR ID and starts nothing by itself. What it sends goes out
 * through core/dmr_net.h, as the answers to pings do: on a quiet channel,
 * past every TX inhibit. The memory is on the heap while the setting net_air
 * is on, in a mode that carries IP.
 */

/**
 * rtx thread: a received packet, with full headers.
 *
 * @param pkt: the packet.
 * @param ownId: own DMR ID.
 */
void netAir_rx(const struct dmrDataPacket *pkt, const uint32_t ownId);

/**
 * @return true while a packet waits for a quiet channel.
 */
bool netAir_waiting(void);

/**
 * rtx thread: take the packet that waits, on a quiet channel.
 *
 * @param pkt: filled.
 * @param now: tick, ms.
 * @return true if there is one that may be sent.
 */
bool netAir_takeTx(struct dmrDataPacket *pkt, const uint32_t now);

/**
 * rtx thread: whether the share of time leaves room for an answer; if so,
 * the transmission that starts now is counted. For the answers to pings.
 *
 * @param now: tick, ms.
 * @return true if it may be sent.
 */
bool netAir_claim(const uint32_t now);

/**
 * Host link thread: count the time on the air, end what is too long, get or
 * free the memory, and take and make packets. To be called every few ms,
 * whatever the settings.
 *
 * @param now: tick, ms.
 * @return enum netLink for netServices_run(): also USB Network, if it is on.
 */
uint8_t netAir_run(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_AIR_H

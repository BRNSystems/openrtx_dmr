/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NETBRIDGE_H
#define NETBRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "protocols/data/dmr_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Between the USB network card (core/netcard.h), the DMR operating mode and
 * the host link, see docs/specs/ip-over-dmr.md. The USB thread hands over
 * the frames of the PC and polls for those to it; the rtx thread takes the
 * packets to send, one at a time, each once the channel is quiet. Its
 * memory is on the heap while the card is shown.
 */

/**
 * What is sent over the air, setting usb_net_tx.
 */
enum netbridgeTx {
    NETBRIDGE_TX_OFF = 0,   ///< Nothing: receive only.
    NETBRIDGE_TX_ON,        ///< Unconfirmed packets, rate 1/2.
    NETBRIDGE_TX_CONFIRMED, ///< Confirmed packets, rate 3/4.
    NETBRIDGE_TX_NUM,
};

/**
 * Start.
 *
 * @param ownId: own DMR ID, 0 if there is none.
 * @param mac: MAC address of the radio's end, 6 bytes.
 * @return 0, -EBUSY if started already, or -ENOMEM.
 */
int netbridge_start(const uint32_t ownId, const uint8_t *mac);

/**
 * Stop and free the memory. Packets still waiting are lost.
 */
void netbridge_stop(void);

/**
 * @return true between start and stop.
 */
bool netbridge_active(void);

/**
 * USB thread: a frame of the PC.
 *
 * @param frame: the frame.
 * @param len: its length.
 * @param out: NETCARD_FRAME_MAX bytes for an answer, not in frame.
 * @return bytes of the answer to send to the PC, 0 for none.
 */
size_t netbridge_fromPc(const uint8_t *frame, const size_t len, uint8_t *out);

/**
 * USB thread: watch the channel, and get the next frame for the PC. To be
 * called until it returns 0, then again every few milliseconds.
 *
 * @param out: NETCARD_FRAME_MAX bytes for the frame.
 * @param now: current time in ms.
 * @return bytes of the frame, 0 for none.
 */
size_t netbridge_poll(uint8_t *out, const long long now);

/**
 * Take another packet of the PC while the last one taken is still on the air,
 * to follow it in the same transmission. That one counts as sent.
 *
 * @param pkt: filled.
 * @return true if there was one.
 */
bool netbridge_takeNext(struct dmrDataPacket *pkt);

/**
 * rtx thread: take another packet for the same radio, to be confirmed together
 * with those taken. netbridge_txDone() then tells the end of all of them.
 *
 * @param pkt: filled, but for the source ID.
 * @return true if the next one in the queue is for that radio.
 */
bool netbridge_takeMore(struct dmrDataPacket *pkt);

/**
 * rtx thread: give packets taken with netbridge_takeMore() back to the queue.
 *
 * @param count: packets that stay taken, from the first one, at least 1.
 */
void netbridge_keep(const size_t count);

/**
 * rtx thread: take the next packet to send.
 *
 * @param pkt: filled, but for the source ID.
 * @return true if there is one: netbridge_txDone() has to follow.
 */
bool netbridge_takeTx(struct dmrDataPacket *pkt);

/**
 * rtx thread: the packet taken was sent, or received when confirmed.
 *
 * @param result: 0 or a negative errno value.
 */
void netbridge_txDone(const int result);

/**
 * rtx thread: a received packet.
 *
 * @param pkt: the packet, of any service.
 * @param ownId: own DMR ID.
 */
void netbridge_rx(const struct dmrDataPacket *pkt, const uint32_t ownId);

/**
 * Host link thread: read what the PC program logged in sent
 * (core/net_auth.h), as from the serial port.
 *
 * @param buf: filled with the bytes.
 * @param len: size of buf.
 * @return bytes read, 0 if there are none.
 */
ssize_t netbridge_read(void *buf, const size_t len);

/**
 * Host link thread: send a host link frame to the PC program logged in, in
 * one datagram. Waits for the one before to leave.
 *
 * @param buf: the frame, encoded.
 * @param len: its length.
 * @return len, or -1 if the PC does not take it or no one is logged in.
 */
ssize_t netbridge_write(const void *buf, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NETBRIDGE_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REMOTE_STATUS_H
#define REMOTE_STATUS_H

#include "core/net_auth.h"
#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Ask another radio how it is, and answer, docs/specs/remote-status.md.
 */

#define REMOTE_STATUS_PORT 4008
#define REMOTE_STATUS_NONCE 8
#define REMOTE_STATUS_MAX 64           ///< Longest datagram.
#define REMOTE_STATUS_TIMEOUT_MS 15000 ///< For an answer.

/**
 * The asked side: what it knows between two datagrams. All zero at first.
 */
struct remoteServer {
    struct netAuthLimit limit;
    uint32_t nonceAt; ///< When the nonce was made, tick in ms.
    uint8_t nonce[REMOTE_STATUS_NONCE];
    bool hasNonce;
};

/**
 * Answer a datagram, as the setting remote_status allows.
 *
 * @param s: the asked side.
 * @param data: the payload.
 * @param len: its length.
 * @param now: tick, ms.
 * @param out: REMOTE_STATUS_MAX bytes for the payload of the answer.
 * @return its bytes, 0 for none.
 */
int remoteStatus_serve(struct remoteServer *s, const uint8_t *data,
                       const size_t len, const uint32_t now, uint8_t *out);

/**
 * How a question stands.
 */
enum remoteState {
    REMOTE_IDLE = 0,
    REMOTE_WAITING, ///< For a quiet channel.
    REMOTE_SENT,    ///< For the answer.
    REMOTE_DONE,    ///< error tells.
};

/**
 * What the other radio said.
 */
struct remoteAnswer {
    uint32_t uptime;   ///< Seconds.
    int32_t latitude;  ///< Millionths of a degree.
    int32_t longitude; ///< Millionths of a degree.
    uint16_t battery;  ///< mV.
    int16_t altitude;  ///< m.
    int16_t error;     ///< 0, -ETIMEDOUT, -EACCES: wrong password, -EAGAIN: too
                       ///< many of them, -EOPNOTSUPP: it tells no more,
                       ///< -ESTALE: ask again, or of dmrNet_check().
    uint8_t state;     ///< enum remoteState.
    uint8_t mode;      ///< enum opmode.
    uint8_t percent;   ///< Of the battery.
    bool hasStatus;    ///< mode and uptime are there.
    bool hasDetails;   ///< The battery is there.
    bool hasPosition;  ///< latitude, longitude and altitude are there.
};

/**
 * The asking side: get the memory. dmrNet_open() has to be called as well.
 *
 * @return 0, or -ENOMEM.
 */
int remoteStatus_open(void);

/**
 * Free the memory. Safe when closed.
 */
void remoteStatus_close(void);

/**
 * Ask a radio.
 *
 * @param station: its DMR ID.
 * @param all: also for what needs the password.
 * @param now: tick, ms.
 * @return 0, -EINVAL for no station, -ENODATA without a password set, or as
 * dmrNet_check().
 */
int remoteStatus_ask(const uint32_t station, const bool all,
                     const uint32_t now);

/**
 * @param answer: filled with what is known.
 */
void remoteStatus_get(struct remoteAnswer *answer);

/**
 * UI thread: time goes on, and answers are read.
 *
 * @param now: tick, ms.
 * @return true if there is something new to show.
 */
bool remoteStatus_poll(const uint32_t now);

/**
 * rtx thread, on a quiet channel: take the packet to send.
 *
 * @param pkt: filled.
 * @param ownId: own DMR ID.
 * @param now: tick, ms.
 * @return true if there is one.
 */
bool remoteStatus_takeTx(struct dmrDataPacket *pkt, const uint32_t ownId,
                         const uint32_t now);

/**
 * rtx thread: a received packet, with full headers.
 *
 * @param pkt: the packet.
 * @param ownId: own DMR ID.
 */
void remoteStatus_rx(const struct dmrDataPacket *pkt, const uint32_t ownId);

#ifdef __cplusplus
}
#endif

#endif // REMOTE_STATUS_H

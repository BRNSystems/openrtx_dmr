/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef XFER_H
#define XFER_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/data/dmr_data.h"
#include "protocols/data/filexfer.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * File transfer between radios, docs/specs/file-transfer.md: the session
 * that joins the chunk engines (protocols/data/filexfer.h), the file
 * system and the DMR data packets. Files are read and written by
 * xfer_poll(), called from the UI thread; the rtx thread only exchanges
 * packets through xfer_rxPacket() and xfer_takeTx().
 */

#define XFER_INBOX "/inbox"      ///< Received files.
#define XFER_SHARE "/share"      ///< Zone files to send.
#define XFER_FREE_MARGIN 16384U  ///< Bytes left free by a received file.
#define XFER_UDP_PORT 50711      ///< In M17, of the private range, RFC 6335.
#define XFER_UNIQUE_MAX 99       ///< Highest "-N" given to a name.
#define XFER_SYNC_BYTES 4096     ///< A part survives a power cut this far.
#define XFER_AGAIN_MS 30000      ///< After a break, between two questions.

/**
 * Directions of a transfer.
 */
enum xferDirection {
    XFER_SEND = 0, ///< This radio sends.
    XFER_RECEIVE,  ///< This radio receives.
};

/**
 * Where the transfer is, for the screen and the host link.
 */
struct xferStatus {
    uint32_t peer;                    ///< DMR ID of the other radio.
    uint32_t generation;              ///< Increments when a transfer ends.
    uint16_t chunk;                   ///< Chunks done.
    uint16_t count;                   ///< Chunks of the file.
    int16_t error;                    ///< Negative errno of a failure.
    uint8_t state;                    ///< enum filexferState.
    uint8_t direction;                ///< enum xferDirection.
    uint8_t retries;                  ///< Times the chunk was sent again.
    uint8_t file;                     ///< Number of the file, from 1.
    uint8_t files;                    ///< Files to send, 0 for a single one.
    uint8_t refused;                  ///< Of them, those the peer refused.
    bool waiting;                     ///< The link broke: asking again.
    bool group;                       ///< For many radios; sent: peer is a
                                      ///< talkgroup.
    char name[FILEXFER_NAME_MAX + 1]; ///< File sent, or received as.
};

/**
 * Start sending a file, or the files of a folder one after the other. Only the
 * caller's decision starts a transmission: check the channel, the TX permission
 * and the own ID before. After a break the radio asks again for as long as the
 * setting file_retry says.
 *
 * @param path: file or folder to send, absolute. Of a folder: not its folders,
 * nor files that are too large, hidden or parts.
 * @param dst: DMR ID of the receiving radio.
 * @param now: time in ms.
 * @return 0, -EBUSY while a transfer runs, -ENOENT, also for a folder without
 * files to send, -EFBIG for a file above
 * FILEXFER_SIZE_MAX, -EINVAL, -ENOMEM or another file system error.
 */
int xfer_send(const char *path, const uint32_t dst, const uint32_t now);

/**
 * As xfer_send(), to all radios of a talkgroup, which do not answer: spare
 * pieces replace what they miss.
 *
 * @param path: file to send, absolute.
 * @param group: talkgroup.
 * @param percent: spare pieces for each 100, 1 to 100.
 * @param now: time in ms.
 * @return as xfer_send().
 */
int xfer_share(const char *path, const uint32_t group, const uint8_t percent,
               const uint32_t now);

/**
 * Whether this radio may start a send now: on a TX-enabled DMR or M17
 * channel, no
 * other TX inhibit, and an own DMR ID set. The caller holds the state mutex.
 *
 * @return 0, -ENOTSUP in another mode, -EPERM for TX off or no own ID,
 * -EBUSY while already transmitting.
 */
int xfer_canSend(void);

/**
 * Cancel the transfer running.
 */
void xfer_cancel(void);

/**
 * Work of the session: the packets received, the packet to send, the file
 * system, timeouts. Calls the file system: never from the rtx thread.
 *
 * @param now: time in ms.
 * @param rxEnabled: accept files from other radios (setting file_rx). The
 * buffers exist while this is set or a transfer runs.
 */
void xfer_poll(const uint32_t now, const bool rxEnabled);

/**
 * @param status: filled with the state of the last or current transfer.
 */
void xfer_status(struct xferStatus *status);

/**
 * The result of a transfer was shown: the state goes back to idle.
 */
void xfer_dismiss(void);

/**
 * A data packet of the channel, from the rtx thread; those of a transfer
 * addressed to this radio are kept for xfer_poll().
 *
 * @param pkt: the packet.
 * @param ownId: this radio's DMR ID.
 */
void xfer_rxPacket(const struct dmrDataPacket *pkt, const uint32_t ownId);

/**
 * Take the packet the session wants sent, from the rtx thread.
 *
 * @param pkt: filled when one is waiting.
 * @return true when pkt holds a packet.
 */
bool xfer_takeTx(struct dmrDataPacket *pkt);

/**
 * Turn a packet taken into a UDP datagram, for a mode that carries IP only.
 *
 * @param pkt: the packet.
 * @param ownId: this radio's DMR ID.
 */
void xfer_toUdp(struct dmrDataPacket *pkt, const uint32_t ownId);

/**
 * The packet taken could not be sent; the rtx thread's answer.
 *
 * @param err: negative errno value.
 */
void xfer_txFailed(const int err);

#ifdef __cplusplus
}
#endif

#endif // XFER_H

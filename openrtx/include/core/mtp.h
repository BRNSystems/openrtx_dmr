/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MTP_H
#define MTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Media Transfer Protocol responder showing the flash file system
 * (core/fs.h) to a PC, see docs/specs/mtp.md. Hardware agnostic: a USB
 * driver moves the containers of the bulk pipes in and out of these
 * functions, all called from one thread. Every transaction is a command,
 * an optional data phase, a response:
 *
 *   mtp_command(packet)
 *   while (mtp_phase() == MTP_PHASE_DATA_IN)  send(mtp_dataIn(...))
 *   while (mtp_phase() == MTP_PHASE_DATA_OUT) mtp_dataOut(receive(...))
 *   send(mtp_response(...))
 *
 * Memory: the state, its buffers and the object table are on the heap
 * between mtp_open() and mtp_close().
 */

#define MTP_PACKET 64        ///< Bytes of a full speed bulk packet.
#define MTP_RESPONSE_MAX 32  ///< Bytes of the longest response container.
#define MTP_MAX_OBJECTS 4096 ///< Objects the table holds at most.

/**
 * Phase of the transaction in progress.
 */
enum mtpPhase {
    MTP_PHASE_COMMAND = 0,  ///< Waiting for a command container.
    MTP_PHASE_DATA_IN = 1,  ///< Sending the data container to the PC.
    MTP_PHASE_DATA_OUT = 2, ///< Receiving the data container from the PC.
    MTP_PHASE_RESPONSE = 3, ///< The response container is ready.
};

/**
 * Allocate the state. A session starts closed.
 *
 * @param serial: the device's serial number, at most 32 characters, as the
 * USB serial number string.
 * @return 0 on success, -EBUSY if open already, -ENOMEM.
 */
int mtp_open(const char *serial);

/**
 * Close the session, any open file (removing an unfinished upload) and free
 * the state. Nothing when not open.
 */
void mtp_close(void);

/**
 * Take a command container, received on the bulk OUT pipe. Anything else,
 * as a zero-length packet after a data phase, is ignored.
 *
 * @param buf: the container.
 * @param len: bytes received.
 * @return 0 when a transaction started, -EINVAL if it was not a command.
 */
int mtp_command(const uint8_t *buf, const size_t len);

/**
 * @return the phase of the transaction, enum mtpPhase.
 */
enum mtpPhase mtp_phase(void);

/**
 * Next bytes of the data container to send, during MTP_PHASE_DATA_IN. The
 * phase becomes MTP_PHASE_RESPONSE after the last byte.
 *
 * @param buf: destination.
 * @param len: room in buf.
 * @return bytes written, less than len only at the end of the container.
 */
size_t mtp_dataIn(uint8_t *buf, const size_t len);

/**
 * Bytes of the data container still to receive, during
 * MTP_PHASE_DATA_OUT: MTP_PACKET before its first packet, whose header
 * tells the length, then exactly the rest.
 *
 * @return bytes to ask the bulk OUT pipe for, never 0 in this phase.
 */
uint32_t mtp_dataLeft(void);

/**
 * Take the next bytes of the data container, during MTP_PHASE_DATA_OUT.
 * The phase becomes MTP_PHASE_RESPONSE after the last byte.
 *
 * @param buf: data received.
 * @param len: bytes received, at most mtp_dataLeft().
 */
void mtp_dataOut(const uint8_t *buf, const size_t len);

/**
 * The PC ended the data out phase early, with a short packet: the
 * operation fails with IncompleteTransfer.
 */
void mtp_dataOutEnd(void);

/**
 * Build the response container, during MTP_PHASE_RESPONSE; the phase then
 * returns to MTP_PHASE_COMMAND.
 *
 * @param buf: at least MTP_RESPONSE_MAX bytes.
 * @return bytes of the container.
 */
size_t mtp_response(uint8_t *buf);

/**
 * Abandon the transaction in progress (class request Cancel, or the pipe
 * reset): an open file is closed, an unfinished upload removed. The next
 * container is a command.
 */
void mtp_cancel(void);

/**
 * Abandon the transaction and close the session (class request Device
 * Reset, or a new USB configuration).
 */
void mtp_reset(void);

/**
 * @return true while the PC has a session open.
 */
bool mtp_sessionOpen(void);

#ifdef __cplusplus
}
#endif

#endif // MTP_H

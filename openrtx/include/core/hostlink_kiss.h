/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_KISS_H
#define HOSTLINK_KISS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/data/ax25.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * AX.25 frames over the host link for a KISS TNC on the PC, see
 * docs/specs/kiss-tnc.md. A frame is as KISS port 0 carries it: addresses,
 * control, PID, information; no flags, no FCS.
 *
 * With the setting kiss_serial a KISS program may also open the port itself:
 * KISS frames have the framing of the host link (core/slip.h) and a data
 * frame starts with HOSTLINK_KISS_DATA, the type of no host link frame.
 */

#define HOSTLINK_KISS_DATA 0x00U       ///< KISS type: data frame, port 0.
#define HOSTLINK_KISS_ADDRESS_BYTES 7U ///< One address field.
#define HOSTLINK_KISS_INFO_MAX 256U    ///< Largest information field.
#define HOSTLINK_KISS_FRAME_MAX 330U   ///< 2 + 8 addresses, 2, 256 bytes.
#define HOSTLINK_KISS_QUEUE_FRAMES 2U  ///< Frames queued each way.
#define HOSTLINK_KISS_STATUS_BYTES 13U ///< Of HOSTLINK_KISS_STATUS.

/**
 * Operations of HOSTLINK_CMD_KISS, the first payload byte.
 */
// clang-format off
enum hostlinkKissOp {
    HOSTLINK_KISS_START  = 0x00, ///< Allocate the queues, deliver frames.
    HOSTLINK_KISS_STOP   = 0x01, ///< Free the queues.
    HOSTLINK_KISS_SEND   = 0x02, ///< An AX.25 frame to transmit.
    /// -, then flags u8 (enum hostlinkKissFlag), frames received u32,
    /// dropped u32, sent u32, counted since START.
    HOSTLINK_KISS_STATUS = 0x03,
};

/**
 * Flags of the HOSTLINK_KISS_STATUS response.
 */
enum hostlinkKissFlag {
    HOSTLINK_KISS_STARTED    = 0x01, ///< START was given.
    HOSTLINK_KISS_TX_ALLOWED = 0x02, ///< A SEND would be accepted now.
};
// clang-format on

/**
 * Pack an AX.25 UI frame as KISS carries it.
 *
 * @param destination: destination address.
 * @param source: source address.
 * @param path: digipeater path, or NULL.
 * @param information: information field.
 * @param length: bytes in information, up to HOSTLINK_KISS_INFO_MAX.
 * @param out: destination of the frame.
 * @param capacity: bytes in out.
 * @return bytes written, 0 if an address is invalid or the frame does not fit.
 */
size_t hostlink_kissPack(const struct ax25_address *destination,
                         const struct ax25_address *source,
                         const struct ax25_path *path,
                         const uint8_t *information, size_t length,
                         uint8_t *out, size_t capacity);

/**
 * Unpack an AX.25 frame. Only UI frames are accepted: control 0x03, PID 0xF0.
 *
 * @param frame: the frame.
 * @param length: bytes in frame.
 * @param destination: receives the destination address.
 * @param source: receives the source address.
 * @param path: receives the digipeater path.
 * @param information: receives the information field.
 * @param capacity: bytes in information.
 * @param informationLength: receives the bytes of the information field.
 * @return true for a well formed UI frame whose information fits.
 */
bool hostlink_kissUnpack(const uint8_t *frame, size_t length,
                         struct ax25_address *destination,
                         struct ax25_address *source, struct ax25_path *path,
                         uint8_t *information, size_t capacity,
                         size_t *informationLength);

/**
 * @param setting: setting kiss_tx.
 * @param aprsMode: the operating mode is APRS.
 * @param txDisabled: txDisable is set.
 * @return true if a frame from the PC may be transmitted.
 */
bool hostlink_kissTxAllowed(bool setting, bool aprsMode, bool txDisabled);

/**
 * Run a HOSTLINK_CMD_KISS command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_KISS_STATUS_BYTES bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -ENOMEM, -EPERM, -EBUSY, -ENOTSUP.
 */
int hostlink_kissCommand(const uint8_t *arg, size_t len, uint8_t *resp,
                         size_t *respLen);

/**
 * Follow the setting kiss_serial: the queues are there while it is on, or
 * from START to STOP. Frames of the PC that may no longer be sent, as the
 * mode changed, are dropped. Called again and again by the host link thread.
 *
 * @param serial: the setting.
 */
void hostlink_kissPoll(bool serial);

/**
 * @return true if received frames go to the port as KISS frames, false if as
 * HOSTLINK_EVT_KISS, which START asks for.
 */
bool hostlink_kissRaw(void);

/**
 * Payload of a HOSTLINK_EVT_KISS event or a KISS data frame, if a frame
 * waits.
 *
 * @param payload: destination, room for HOSTLINK_KISS_FRAME_MAX bytes.
 * @return bytes in payload, 0 if no frame waits.
 */
size_t hostlink_kissEvent(uint8_t *payload);

/**
 * Stop the bridge, when a write to the port failed.
 */
void hostlink_kissEventsOff(void);

/**
 * Queue a received frame for the PC, if the bridge is started. Dropped,
 * and counted, when the queue is full. Called from the rtx thread.
 *
 * @param destination: destination of the frame.
 * @param source: source of the frame.
 * @param path: digipeater path of the frame.
 * @param information: information field.
 * @param length: bytes in information.
 */
void hostlink_kissRx(const struct ax25_address *destination,
                     const struct ax25_address *source,
                     const struct ax25_path *path, const uint8_t *information,
                     size_t length);

/**
 * @return true if a frame of the PC waits for the rtx thread.
 */
bool hostlink_kissTxPending(void);

/**
 * Take the frame the PC asked to send, if any. Called from the rtx thread,
 * which checks hostlink_kissTxAllowed() again before sending it.
 *
 * @param destination: receives the destination address.
 * @param source: receives the source address.
 * @param path: receives the digipeater path.
 * @param information: receives the information field.
 * @param capacity: bytes in information, at least HOSTLINK_KISS_INFO_MAX.
 * @param length: receives the bytes in information.
 * @return true if a frame was taken.
 */
bool hostlink_kissTakeTx(struct ax25_address *destination,
                         struct ax25_address *source, struct ax25_path *path,
                         uint8_t *information, size_t capacity, size_t *length);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_KISS_H

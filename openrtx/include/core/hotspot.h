/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOTSPOT_H
#define HOTSPOT_H

#include "rtx/rtx.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The radio as the modem of a hotspot program on the PC: undecoded frames of
 * the mode in use, both ways over the host link. See docs/specs/mmdvm.md.
 */

#define HOTSPOT_DATA_MAX 120U    ///< Largest data of a frame.
#define HOTSPOT_STATUS_BYTES 16U ///< Of HOSTLINK_HOTSPOT_STATUS.

/**
 * Operations of HOSTLINK_CMD_HOTSPOT, the first payload byte.
 */
// clang-format off
enum hostlinkHotspotOp {
    HOSTLINK_HOTSPOT_START  = 0x00, ///< Allocate the queues, deliver frames.
    HOSTLINK_HOTSPOT_STOP   = 0x01, ///< Free the queues.
    HOSTLINK_HOTSPOT_SEND   = 0x02, ///< Type u8 and data of a frame.
    /// -, then flags u8 (enum hostlinkHotspotFlag), mode u8, free bytes u16,
    /// frames received u32, dropped u32, sent u32, counted since START.
    HOSTLINK_HOTSPOT_STATUS = 0x03,
};

/**
 * Flags of the HOSTLINK_HOTSPOT_STATUS response.
 */
enum hostlinkHotspotFlag {
    HOSTLINK_HOTSPOT_STARTED    = 0x01, ///< START was given.
    HOSTLINK_HOTSPOT_TX_ALLOWED = 0x02, ///< A SEND would be accepted now.
    HOSTLINK_HOTSPOT_SENDING    = 0x04, ///< Transmitting for the PC.
};

/**
 * Types of a frame, as in the MMDVM protocol.
 */
enum hotspotFrame {
    HOTSPOT_NONE         = 0x00, ///< No frame.
    HOTSPOT_DSTAR_HEADER = 0x10, ///< 41 bytes, the check included.
    HOTSPOT_DSTAR_DATA   = 0x11, ///< 9 bytes of voice, 3 of slow data.
    HOTSPOT_DSTAR_LOST   = 0x12, ///< Received without an end.
    HOTSPOT_DSTAR_END    = 0x13, ///< End of a transmission.
    HOTSPOT_YSF_DATA     = 0x20, ///< 120 bytes, the sync word included.
    HOTSPOT_YSF_LOST     = 0x22, ///< The signal is gone.
};
// clang-format on

/**
 * Handle HOSTLINK_CMD_HOTSPOT. Host link thread only.
 *
 * @param arg: operation and its payload.
 * @param len: bytes in arg.
 * @param resp: destination of the response.
 * @param respLen: receives the bytes in resp.
 * @return 0 or a negative errno value.
 */
int hotspot_command(const uint8_t *arg, size_t len, uint8_t *resp,
                    size_t *respLen);

/**
 * Payload of a HOSTLINK_EVT_HOTSPOT event, if a frame waits.
 *
 * @param payload: destination, room for 1 + HOTSPOT_DATA_MAX bytes.
 * @return bytes in payload, 0 if no frame waits.
 */
size_t hotspot_event(uint8_t *payload);

/**
 * Stop, when the PC is gone. Host link thread only.
 */
void hotspot_stop(void);

/**
 * Let what is queued be transmitted, within the limits of all that relays.
 * To be called often from the host link thread, after relayTx_run().
 *
 * @param now: tick, ms.
 */
void hotspot_run(uint32_t now);

/**
 * @return true from START to STOP.
 */
bool hotspot_isStarted(void);

/**
 * Queue a received frame for the PC, if it wants them. rtx thread.
 *
 * @param type: enum hotspotFrame.
 * @param data: as many bytes as the type has, NULL for none.
 */
void hotspot_receive(uint8_t type, const uint8_t *data);

/**
 * Whether to start a transmission for the PC now. rtx thread.
 *
 * @param status: current RTX status.
 * @return true if frames of its mode wait, and may be sent.
 */
bool hotspot_maySend(const rtxStatus_t *status);

/**
 * Take the next frame to transmit, waiting a moment for it. rtx thread.
 *
 * @param data: destination, HOTSPOT_DATA_MAX bytes.
 * @param waitMs: longest wait.
 * @return enum hotspotFrame, HOTSPOT_NONE to end the transmission.
 */
uint8_t hotspot_take(uint8_t *data, uint32_t waitMs);

/**
 * A transmission for the PC is over. Nothing happens if there was none.
 * rtx thread.
 *
 * @param ended: false if it was cut off: what is left of it is dropped.
 */
void hotspot_sent(bool ended);

#ifdef __cplusplus
}
#endif

#endif // HOTSPOT_H

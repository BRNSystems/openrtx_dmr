/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_RECORDER_H
#define HOSTLINK_RECORDER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_RECORDER, the first payload byte: the voice
 * recorder (docs/specs/voice-recorder.md). The recordings are listed and
 * fetched with the file commands, in /rec.
 */
// clang-format off
enum hostlinkRecorderOp {
    HOSTLINK_RECORDER_STATUS = 0x00, ///< -: the status.
    HOSTLINK_RECORDER_RECORD = 0x01, ///< Source (1): 0 radio, 1 microphone.
    HOSTLINK_RECORDER_STOP   = 0x02, ///< -: ends a recording, playback, send.
    HOSTLINK_RECORDER_PLAY   = 0x03, ///< Path: play to the speaker.
    HOSTLINK_RECORDER_PAUSE  = 0x04, ///< -: pause or resume.
    HOSTLINK_RECORDER_SEND   = 0x05, ///< Path: send over the air.
};
// clang-format on

/**
 * The recorder status: state (1), enum recorderState, flags (1), enum
 * recorderFlag, frames (4) of the file written, played or sent, frames
 * dropped since boot (4), name length (1), name.
 *
 * @param p: room for 11 + REC_NAME_SIZE bytes.
 * @return bytes written.
 */
size_t hostlink_recorderStatus(uint8_t *p);

/**
 * Run a HOSTLINK_CMD_RECORDER command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte, room for the
 * status.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, or the error of the recorder call (core/recorder.h).
 */
int hostlink_recorderCommand(const uint8_t *arg, const size_t len,
                             uint8_t *resp, size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_RECORDER_H

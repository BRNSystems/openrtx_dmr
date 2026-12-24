/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_M17_H
#define HOSTLINK_M17_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_M17, the first payload byte.
 */
// clang-format off
enum hostlinkM17Op {
    HOSTLINK_M17_STATUS     = 0x00, ///< BERT counters, last heard, settings.
    HOSTLINK_M17_BERT       = 0x01, ///< BERT mode u8, enum m17BertMode.
    HOSTLINK_M17_BERT_CLEAR = 0x02, ///< Clear the BERT counters.
    HOSTLINK_M17_COMMAND    = 0x03, ///< Command, when, module, name.
    HOSTLINK_M17_DEST       = 0x04, ///< Destination, 0-9 characters.
    HOSTLINK_M17_SETTINGS   = 0x05, ///< Cmd send, cmd length, busy wait.
};
// clang-format on

/**
 * When HOSTLINK_M17_COMMAND sends its command.
 */
enum hostlinkM17When {
    HOSTLINK_M17_ON_PTT = 0, ///< As the destination of the next TX.
    HOSTLINK_M17_NOW,        ///< At once.
    HOSTLINK_M17_AS_SETTING, ///< As the Cmd Send setting says.
};

#define HOSTLINK_M17_STATUS_BYTES 41 ///< HOSTLINK_M17_STATUS response.

/**
 * Run a HOSTLINK_CMD_M17 command, from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_M17_STATUS_BYTES.
 * @param respLen: set to the bytes in resp.
 * @return 0, or -EINVAL, -EPERM (not in M17, TX disabled), -ENOTSUP.
 */
int hostlink_m17Command(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_M17_H

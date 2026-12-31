/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_BOARD_H
#define NET_BOARD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The message board of the web page, docs/specs/net-services.md: notes in one
 * file of a fixed size, where a new one replaces the oldest. From one thread.
 */

#define NET_BOARD_DIR "/msg"
#define NET_BOARD_FILE NET_BOARD_DIR "/board.bin"
#define NET_BOARD_NOTES 32
#define NET_BOARD_NAME_SIZE 17  ///< Of a name, with the NUL.
#define NET_BOARD_TEXT_SIZE 101 ///< Of a text, with the NUL.

/**
 * A note, as stored, 128 bytes.
 */
struct netNote {
    uint32_t number;  ///< From 1, 0: no note.
    uint32_t minutes; ///< UTC, as sms_history_minutes(), 0: unknown.
    char name[NET_BOARD_NAME_SIZE];
    char text[NET_BOARD_TEXT_SIZE];
    uint8_t reserved[2];
};

/**
 * Read a note.
 *
 * @param index: 0 for the newest.
 * @param note: filled; its texts are NUL terminated whatever the file holds.
 * @return 0, -ENOENT past the oldest, or the error of the file system.
 */
int netBoard_read(const size_t index, struct netNote *note);

/**
 * Write a note.
 *
 * @param note: name, text and time; the rest is filled.
 * @param now: tick, ms.
 * @return 0, -EINVAL without a text, -EAGAIN too soon after the last one,
 * -EBUSY while transmitting, or the error of the file system.
 */
int netBoard_add(struct netNote *note, const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // NET_BOARD_H

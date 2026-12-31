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
 * The message board of the web page, docs/specs/web-guests.md: notes in one
 * file of a fixed size, where a new one takes the place of the oldest. New
 * ones wait in memory to be written together. From one thread, but for
 * netBoard_flush().
 */

#define NET_BOARD_DIR "/msg"
#define NET_BOARD_FILE NET_BOARD_DIR "/board.bin"
#define NET_BOARD_NOTES 64
#define NET_BOARD_WAITING 4         ///< Notes in memory at most.
#define NET_BOARD_WAIT_MS 60000     ///< Time they wait there.
#define NET_BOARD_AT_ONCE 4         ///< Notes taken at once,
#define NET_BOARD_OWNER_MS 10000    ///< then one in this time,
#define NET_BOARD_GUEST_MS 30000    ///< and from guests in this.
#define NET_BOARD_NAME_SIZE 17      ///< Of a name, with the NUL.
#define NET_BOARD_TEXT_SIZE 101     ///< Of a text, with the NUL.

/**
 * Bits of netNote.flags.
 */
enum netNoteFlag {
    NET_NOTE_OWNER = 0x01, ///< Written with the password.
};

/**
 * A note, as stored, 128 bytes.
 */
struct netNote {
    uint32_t number;  ///< From 1, 0: no note.
    uint32_t minutes; ///< UTC, as sms_history_minutes(), 0: unknown.
    char name[NET_BOARD_NAME_SIZE];
    char text[NET_BOARD_TEXT_SIZE]; ///< Empty: it was deleted.
    uint8_t flags;                  ///< enum netNoteFlag.
    uint8_t reserved;
};

/**
 * @return number of the newest note, 0 without any. The others have the
 * numbers below, down to NET_BOARD_NOTES of them.
 */
uint32_t netBoard_newest(void);

/**
 * Read a note.
 *
 * @param number: its number.
 * @param note: filled; its texts are NUL terminated whatever the file holds.
 * @return 0, -ENOENT without such a note, or the error of the file system.
 */
int netBoard_read(const uint32_t number, struct netNote *note);

/**
 * Take a note.
 *
 * @param note: name, text, time and flags; the number is filled in.
 * @param now: tick, ms.
 * @return 0, -EINVAL without a text, -EAGAIN too soon after others, -EBUSY
 * if it has to be written now and the radio transmits, or the error of the
 * file system.
 */
int netBoard_add(struct netNote *note, const uint32_t now);

/**
 * Delete a note.
 *
 * @param number: its number.
 * @return 0, -ENOENT, -EBUSY while the radio transmits, or the error of the
 * file system.
 */
int netBoard_delete(const uint32_t number);

/**
 * Write the notes that waited long enough. To be called now and then.
 *
 * @param now: tick, ms.
 */
void netBoard_run(const uint32_t now);

/**
 * Write the notes that wait, from any thread.
 *
 * @return 0, or the error of the file system: then they go on waiting.
 */
int netBoard_flush(void);

#ifdef __cplusplus
}
#endif

#endif // NET_BOARD_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SMS_HISTORY_FILE_H
#define SMS_HISTORY_FILE_H

#include "protocols/data/sms_history.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The inbox ring of sms_history.h kept in files of the flash file system
 * (CONFIG_SMS_FILE, docs/specs/storage-on-fs.md): sector n of the ring is the
 * file /sms/inbox/NN, NN two hex digits. A missing file, or the bytes past
 * its end, read as erased; an erase removes the file; a write rewrites the
 * file whole through NN.tmp and a rename. The last sector read is kept in a
 * 4 KB heap copy, dropped when fs_generation() changes. Calls the file
 * system: never from the rtx thread.
 */

#define SMS_HISTORY_FILE_DIR "/sms"         ///< Parent of the inbox.
#define SMS_HISTORY_FILE_INBOX "/sms/inbox" ///< One file per sector.

/**
 * Set up a history store over the inbox files.
 *
 * @param store: history store.
 * @return 0 on success, -ENOMEM.
 */
int sms_history_file_init(struct sms_history_store *store);

/**
 * Free the copy of a store set up by sms_history_file_init().
 *
 * @param store: history store.
 */
void sms_history_file_terminate(struct sms_history_store *store);

#ifdef __cplusplus
}
#endif

#endif // SMS_HISTORY_FILE_H

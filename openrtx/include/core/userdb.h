/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USERDB_H
#define USERDB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR user database (CONFIG_USER_DB, docs/specs/storage-on-fs.md): DMR ID to
 * callsign and name, in /db/users.bin of the flash file system, built on the
 * PC by `rtxctl.py userdb-build` from a CSV. Calls the file system: never
 * from the rtx thread. Not reentrant: one thread (the UI) looks users up.
 */

#define USERDB_PATH "/db/users.bin" ///< The database file.
#define USERDB_CALL_SIZE 8          ///< Bytes of a callsign in a record.
#define USERDB_NAME_SIZE 13         ///< Bytes of a name in a record.

/**
 * A user found in the database.
 */
struct userdbEntry {
    uint32_t id;                         ///< DMR ID.
    char callsign[USERDB_CALL_SIZE + 1]; ///< Callsign, NUL terminated.
    char name[USERDB_NAME_SIZE + 1];     ///< Name, NUL terminated.
};

/**
 * Look a DMR ID up. The last ID asked and its answer are remembered, until
 * the file system changes (fs_generation()), so asking again for the same ID
 * reads nothing.
 *
 * @param id: DMR ID.
 * @param entry: filled with the user on success.
 * @return 0 on success, -ENOENT when the ID is not in the database, -ENODEV
 * without a volume or a database, -EIO for a database that does not check or
 * a read error.
 */
int userdb_lookup(const uint32_t id, struct userdbEntry *entry);

/**
 * Look a callsign up. The database is sorted by ID, so this reads all of it:
 * seconds for a large one. From any thread but the rtx one.
 *
 * @param callsign: the callsign, upper or lower case.
 * @param id: set to the DMR ID on success.
 * @return 0, -ENOENT, -EEXIST when it has several IDs, -ENOMEM, -ENODEV and
 * -EIO as userdb_lookup().
 */
int userdb_findCallsign(const char *callsign, uint32_t *id);

#ifdef __cplusplus
}
#endif

#endif // USERDB_H

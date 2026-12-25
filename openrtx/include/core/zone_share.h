/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ZONE_SHARE_H
#define ZONE_SHARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A zone with its channels as one CSV file, to send to another radio
 * (docs/specs/file-transfer.md): a line "#zone,<name>", the channels.csv
 * header, one line per channel in the zone's order. Contact, scan list and
 * group list indices mean something only in one codeplug and are left
 * out. Calls the file system and the codeplug: never from the rtx thread.
 */

#define ZONE_SHARE_SUFFIX ".zone.csv" ///< End of a zone file's name.

/**
 * What an import did.
 */
struct zoneShareReport {
    uint16_t added;    ///< Channels written to a free slot.
    uint16_t reused;   ///< Channels the codeplug had already.
    uint16_t skipped;  ///< Lines not understood, or without room.
    uint16_t zone;     ///< Number of the zone written, from 1; 0 for none.
};

/**
 * Write a zone and its channels to a file in XFER_SHARE.
 *
 * @param zone: position of the zone, from 0.
 * @param path: set to the file written, "<zone name>.zone.csv" cleaned.
 * @param size: bytes of path.
 * @return 0, -ENOENT for an empty zone slot, -ENODEV without a volume, or
 * another negative errno value.
 */
int zoneShare_export(const uint16_t zone, char *path, const size_t size);

/**
 * Read a zone file into the codeplug: every channel line is added, or taken
 * as the channel the codeplug has already, then the zone of that name is
 * written (an existing one of the same name is replaced). Nothing else in
 * the codeplug changes.
 *
 * @param path: the file.
 * @param report: filled with what was done; may be NULL.
 * @return 0, -EINVAL for a file that is not a zone file, -ENOSPC when no
 * zone slot is free, -ENOMEM, or another negative errno value.
 */
int zoneShare_import(const char *path, struct zoneShareReport *report);

/**
 * @param name: a file name.
 * @return true if it ends in ZONE_SHARE_SUFFIX.
 */
bool zoneShare_isZoneFile(const char *name);

#ifdef __cplusplus
}
#endif

#endif // ZONE_SHARE_H

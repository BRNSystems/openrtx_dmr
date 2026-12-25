/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CODEPLUG_CSV_H
#define CODEPLUG_CSV_H

#include <stdbool.h>
#include "core/text_file.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The codeplug as CSV files in /config (docs/specs/config-files.md),
 * through the cps_* interface, whatever stores the codeplug. The radio
 * keeps using its own codeplug; the files are an export, and an import
 * that writes back the records that differ. /config/README.txt explains
 * the columns. Calls the file system: never from the rtx thread.
 */

#define CODEPLUG_CSV_CHANNELS "/config/channels.csv" ///< Channels.
#define CODEPLUG_CSV_CONTACTS "/config/contacts.csv" ///< Contacts.
#define CODEPLUG_CSV_ZONES "/config/zones.csv"       ///< Zones (banks).
#define CODEPLUG_CSV_README "/config/README.txt"     ///< Column help.
#define CODEPLUG_CSV_LINE_MAX 640 ///< Longest line read, a zone's.
#define CODEPLUG_CSV_ZONE_MAX 128 ///< Channels of a zone read.

/**
 * The files, as bits of a mask.
 */
enum codeplugCsvFile {
    CODEPLUG_CSV_FILE_CONTACTS = 0x01, ///< contacts.csv.
    CODEPLUG_CSV_FILE_CHANNELS = 0x02, ///< channels.csv.
    CODEPLUG_CSV_FILE_ZONES = 0x04,    ///< zones.csv.
    CODEPLUG_CSV_FILE_ALL = 0x07,      ///< All three.
};

/**
 * Write the CSV files and README.txt from the codeplug. A file whose
 * content would not change is not written again.
 *
 * @return 0, -ENODEV without a volume, -ENOMEM, or the file system's error.
 */
int codeplugCsv_export(void);

/**
 * Write the records of the CSV files back to the codeplug, contacts first,
 * then channels, then zones. Only the records that differ are written. A
 * line that is not understood or that the codeplug refuses is skipped and
 * logged. With mirror set, a channel or contact present in the codeplug
 * but missing from a file that has at least one record and no skipped
 * lines is deleted; zones are never deleted. An error can leave earlier
 * records already written.
 *
 * @param files: enum codeplugCsvFile bits of the files to read; a missing
 * file is left out.
 * @param mirror: delete what a file leaves out.
 * @param report: filled with the lines of all files; may be NULL.
 * @return 0, -ENODEV, -ENOMEM, -EINVAL for a file without its header, or
 * an error from the file or codeplug store.
 */
int codeplugCsv_import(const uint8_t files, const bool mirror,
                       struct textReport *report);

#ifdef __cplusplus
}
#endif

#endif // CODEPLUG_CSV_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CONFIG_SYNC_H
#define CONFIG_SYNC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The configuration files around a time the PC may change them (USB
 * Files): their size and CRC are noted before, and compared after, so the
 * radio applies only the files that changed (docs/specs/config-files.md).
 * From the UI thread.
 */

/**
 * The configuration files, as bits of the masks below.
 */
enum configFile {
    CONFIG_FILE_CONTACTS = 0x01, ///< contacts.csv, CODEPLUG_CSV_FILE_*.
    CONFIG_FILE_CHANNELS = 0x02, ///< channels.csv.
    CONFIG_FILE_ZONES = 0x04,    ///< zones.csv.
    CONFIG_FILE_CODEPLUG = 0x07, ///< The three CSV files.
    CONFIG_FILE_SETTINGS = 0x08, ///< /config/settings.ini.
};

/**
 * Note the size and CRC of every configuration file; a missing file is
 * noted as missing.
 */
void configSync_mark(void);

/**
 * @return the enum configFile bits of the files that differ from what
 * configSync_mark() noted: written, created or removed.
 */
uint8_t configSync_changed(void);

#ifdef __cplusplus
}
#endif

#endif // CONFIG_SYNC_H

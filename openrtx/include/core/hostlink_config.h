/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_CONFIG_H
#define HOSTLINK_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_CONFIG, the first payload byte. The PC
 * changes the files of /config with the file commands, then asks the
 * radio to read them (docs/specs/config-files.md).
 */
// clang-format off
enum hostlinkConfigOp {
    HOSTLINK_CONFIG_RELOAD = 0x00, ///< Read settings.ini again.
    HOSTLINK_CONFIG_EXPORT = 0x01, ///< Write the codeplug CSV files.
    HOSTLINK_CONFIG_IMPORT = 0x02, ///< Files (1), then read them back.
    HOSTLINK_CONFIG_SAVE = 0x03,   ///< Write what changed to settings.ini.
    HOSTLINK_CONFIG_SET = 0x04,    ///< Set one: name, NUL, value.
    HOSTLINK_CONFIG_PROFILE_SAVE = 0x05, ///< Save as a profile: its name.
    HOSTLINK_CONFIG_PROFILE_LOAD = 0x06, ///< Switch: flags (1), name.
    HOSTLINK_CONFIG_PROFILE_DIFF = 0x07, ///< Changes: first (2), name.
};

#define HOSTLINK_PROFILE_ALL 0x01     ///< Flag: also what must be asked for.
#define HOSTLINK_PROFILE_DIFF_MAX 480 ///< Bytes answered by PROFILE_DIFF.
// clang-format on

/**
 * Run a HOSTLINK_CMD_CONFIG command, from the host link thread.
 * HOSTLINK_CONFIG_RELOAD and HOSTLINK_CONFIG_IMPORT answer lines applied
 * (2), lines skipped (2) and the number of the first skipped line (2), 0
 * for none. IMPORT takes the enum codeplugCsvFile bits of the files to
 * read and follows the csv_merge setting; EXPORT answers nothing.
 * HOSTLINK_CONFIG_SAVE answers 1 while something is not saved yet, and has
 * the UI thread save it: ask again until it answers 0. Without it a reload
 * undoes what was changed in the seconds before.
 * HOSTLINK_CONFIG_SET takes the name of settings.ini, with or without its
 * section ("ui.brightness"), and the value as text without quotes. It
 * answers nothing.
 * The PROFILE operations work on the settings profiles of core/profile.h.
 * LOAD answers the settings changed (2), those left out as the flag was not
 * set (2) and the lines of the file skipped (2). DIFF answers the number of
 * settings that differ (2) and their names from the first-th on, as many as
 * fit, each ended by a newline and with a '!' before one to be asked for.
 * RELOAD, IMPORT, SET and the PROFILE operations change nothing while the radio transmits: the PC
 * asks again once it is done.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte: room for
 * HOSTLINK_PROFILE_DIFF_MAX bytes.
 * @param respLen: set to the bytes in resp.
 * @return 0, -EINVAL, -ENOTSUP, -EBUSY while the UI queue is full or
 * while transmitting, or the error of the load: -ENOENT without a file,
 * -ENODEV without a volume. SET: -ENOENT for an unknown name or a wrong
 * section, or the error of settings_setText().
 */
int hostlink_configCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                           size_t *respLen);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_CONFIG_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_FILE_H
#define SETTINGS_FILE_H

#include "core/settings.h"
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Settings and VFO in a file of the flash file system (CONFIG_SETTINGS_FILE,
 * docs/specs/storage-on-fs.md): /sys/settings.bin, replaced whole through
 * /sys/settings.tmp and a rename, with a header holding the sizes of both
 * structures and a CRC over them. Calls the file system: never from the rtx
 * thread.
 */

#define SETTINGS_FILE_DIR "/sys"                   ///< Directory of the file.
#define SETTINGS_FILE_PATH "/sys/settings.bin"     ///< The settings file.
#define SETTINGS_FILE_TMP_PATH "/sys/settings.tmp" ///< Written, then renamed.
#define SETTINGS_FILE_BAD_PATH "/sys/settings.bad" ///< A file that failed.

/**
 * Load the settings and the VFO: from the settings file, else from a
 * complete temporary file a cut save left behind. A settings file that fails
 * its checks is renamed SETTINGS_FILE_BAD_PATH, never removed. The bytes a
 * file does not hold, from a firmware whose structures were shorter, are left
 * as they are: fill both with their defaults first. Nothing is changed when
 * no file checks.
 *
 * @param settings: settings, filled from the file.
 * @param vfo: VFO channel, filled from the file.
 * @return 0 on success, -ENODEV while no volume is mounted, -ENOENT when no
 * file checks, -ENOMEM.
 */
int settingsFile_load(settings_t *settings, channel_t *vfo);

/**
 * Save the settings and the VFO, replacing the settings file atomically: a
 * power cut leaves the old file or the new one.
 *
 * @param settings: settings to save.
 * @param vfo: VFO channel to save.
 * @return 0 on success, -ENODEV while no volume is mounted, or the negative
 * errno value of the file system; the old file stays on failure.
 */
int settingsFile_save(const settings_t *settings, const channel_t *vfo);

#ifdef __cplusplus
}
#endif

#endif // SETTINGS_FILE_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CONFIG_FILE_H
#define CONFIG_FILE_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"
#include "core/settings.h"
#include "core/text_file.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The settings as a text file on the flash file system
 * (CONFIG_SETTINGS_INI, docs/specs/config-files.md): /config/settings.ini,
 * "[section]" headers and "key = value" lines, named from the settings table
 * (core/settings_table.h), VFO A and B in [vfo_a] and [vfo_b] with the
 * fields of core/channel_text.h. Read line by line through one small heap
 * buffer. Calls the file system: never from the rtx thread.
 */

#define CONFIG_DIR "/config"                        ///< Directory.
#define CONFIG_SETTINGS_PATH "/config/settings.ini" ///< The settings file.
#define CONFIG_SETTINGS_TMP "/config/settings.tmp"  ///< Written, renamed.
#define CONFIG_KEYS_TMP "/config/keys.tmp"          ///< configFile_saveKeys().
#define CONFIG_LINE_MAX 256 ///< Longest line read; longer ones are skipped.

/**
 * Load the settings and the VFO from the settings file over the values
 * already in them: a key the file does not have keeps its value. A line
 * that is not understood, or a value out of range, is skipped and logged;
 * the rest still applies.
 *
 * @param settings: settings, changed by the file.
 * @param vfo: VFO A, changed by the file.
 * @param report: filled with what was found; may be NULL.
 * @return 0, -ENODEV while no volume is mounted, -ENOENT without a file,
 * -ENOMEM, or the file system's error.
 */
int configFile_load(settings_t *settings, channel_t *vfo,
                    struct textReport *report);

/**
 * Write the settings file through a temporary file and a rename: a power
 * cut leaves the old file or the new one. Every setting is written, with
 * its range as a comment.
 *
 * @param settings: settings to save.
 * @param vfo: VFO A.
 * @param stop: asked before each line, true to give up without another write
 * to the flash; may be NULL.
 * @return 0, -ENODEV while no volume is mounted, -ENOMEM, -ECANCELED when
 * stopped, or the file system's error; the old file stays on failure.
 */
int configFile_save(const settings_t *settings, const channel_t *vfo,
                    bool (*stop)(void));

/**
 * Load some settings from a file of the same format, without VFOs, over the
 * values already there. A setting not wanted is a line refused.
 *
 * @param path: the file.
 * @param settings: settings, changed by the file.
 * @param wanted: true for a setting the file may hold.
 * @param report: filled with what was found; may be NULL.
 * @return as configFile_load().
 */
int configFile_loadKeys(const char *path, settings_t *settings,
                        bool (*wanted)(const uint16_t id),
                        struct textReport *report);

/**
 * Write some settings to a file, without the help texts, through a
 * temporary file and a rename. One caller at a time.
 *
 * @param dir: directory of the file, created if its parent exists.
 * @param path: the file.
 * @param settings: settings to save.
 * @param wanted: true for a setting to write.
 * @param head: text written first.
 * @return as configFile_save().
 */
int configFile_saveKeys(const char *dir, const char *path,
                        const settings_t *settings,
                        bool (*wanted)(const uint16_t id), const char *head);

#ifdef __cplusplus
}
#endif

#endif // CONFIG_FILE_H

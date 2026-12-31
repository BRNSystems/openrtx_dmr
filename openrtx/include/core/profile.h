/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PROFILE_H
#define PROFILE_H

#include "core/settings.h"
#include "core/text_file.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Settings profiles: the settings under a name on the flash file system
 * (docs/specs/settings-profiles.md). A profile never holds a secret or a
 * calibration, and what may make the radio transmit is switched only when
 * it was asked for. The functions with files never run on the rtx thread.
 */

#define PROFILE_DIR "/config/profiles"
#define PROFILE_EXT ".ini"
#define PROFILE_NAME_MAX 16 ///< Characters of a name.
/// Bytes of a path: the directory, '/', the name, the extension.
#define PROFILE_PATH_SIZE \
    (sizeof(PROFILE_DIR) + PROFILE_NAME_MAX + sizeof(PROFILE_EXT))

/**
 * What a profile does with a setting.
 */
enum profileRule {
    PROFILE_NEVER = 0,  ///< Not part of a profile.
    PROFILE_FREE,       ///< Switched.
    PROFILE_ASK,        ///< Asked first, unless back to its default.
    PROFILE_ASK_ALWAYS, ///< Asked first.
};

/**
 * What a switch did.
 */
struct profileResult {
    uint16_t changed; ///< Settings changed.
    uint16_t left;    ///< Settings left out, as they were not asked for.
};

/**
 * @param id: a setting.
 * @return its enum profileRule; one the code does not know is PROFILE_ASK.
 */
uint8_t profile_rule(const uint16_t id);

/**
 * @param name: name of a profile.
 * @param len: its length.
 * @return true for 1 to PROFILE_NAME_MAX letters, digits, '-' and '_'.
 */
bool profile_nameOk(const char *name, const size_t len);

/**
 * The name of the profile in a file of PROFILE_DIR.
 *
 * @param name: set to the name, PROFILE_NAME_MAX + 1 bytes.
 * @param file: name of the file.
 * @return false if it is no profile.
 */
bool profile_fromFile(char *name, const char *file);

/**
 * Save settings as a profile, replacing one of that name.
 *
 * @param name: its name.
 * @param settings: the settings.
 * @return 0, -EINVAL for a wrong name, or as configFile_save().
 */
int profile_save(const char *name, const settings_t *settings);

/**
 * Read a profile over a copy of the present settings.
 *
 * @param name: its name.
 * @param settings: the copy, changed to what the profile wants.
 * @param report: filled with what was found; may be NULL.
 * @return 0, -EINVAL for a wrong name, or as configFile_load().
 */
int profile_read(const char *name, settings_t *settings,
                 struct textReport *report);

/**
 * Remove a profile.
 *
 * @param name: its name.
 * @return 0, -EINVAL for a wrong name, or the file system's error.
 */
int profile_remove(const char *name);

/**
 * @param id: a setting.
 * @param now: the present settings.
 * @param wanted: those of the profile.
 * @return true if switching to the profile would change it.
 */
bool profile_differs(const uint16_t id, const settings_t *now,
                     const settings_t *wanted);

/**
 * @param id: a setting that differs.
 * @param wanted: the settings of the profile.
 * @return true if it must be asked for: it could make the radio transmit, or
 * lifts a limit.
 */
bool profile_asks(const uint16_t id, const settings_t *wanted);

/**
 * Switch to the settings of a profile. The caller holds the lock of now.
 *
 * @param now: the present settings, changed.
 * @param wanted: those of the profile.
 * @param all: also those that must be asked for.
 * @return what was done.
 */
struct profileResult profile_apply(settings_t *now, const settings_t *wanted,
                                   const bool all);

#ifdef __cplusplus
}
#endif

#endif // PROFILE_H

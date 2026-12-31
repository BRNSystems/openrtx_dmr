/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_HELP_H
#define SETTINGS_HELP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Between the parts of a menu path, as "Settings > Display > Timer".
#define HELP_PATH_SEPARATOR " > "

/// Longest of the parts, with its NUL, rounded up.
#define HELP_SIZE 352
/// Longest of the menu paths and names of values, the same way.
#define HELP_LABEL_SIZE 56

/**
 * What the settings file says about a setting in its comments, so that
 * the file can be edited in a plain text editor: where the setting is on
 * the radio, what it does and what its values mean. These texts are packed
 * in the image, 21 KB instead of 53, and unpacked here.
 */
enum settingHelpPart {
    HELP_WHERE,   ///< Menu path and label on the LCD.
    HELP_TEXT,    ///< What it does, units; may hold '\n'.
    HELP_CHOICES, ///< Names of the values from the minimum, '|' between
                  ///< them; none for a plain number.
};

/**
 * Unpack a part of the help of a setting.
 *
 * @param id: setting id, below SETTING_COUNT.
 * @param part: which part.
 * @param buf: filled with the part, cut to the size; empty without one.
 * @param size: bytes of buf, 0 to ask for the length.
 * @return length of the part, uncut, 0 when there is nothing to say.
 */
size_t settings_help(const uint16_t id, const enum settingHelpPart part,
                     char *buf, const size_t size);

/**
 * The label of a setting: the end of its menu path, else its name in the
 * settings file.
 *
 * @param id: setting id, below SETTING_COUNT.
 * @param buf: filled with the label, cut to the size.
 * @param size: bytes of buf, not 0.
 */
void settings_helpLabel(const uint16_t id, char *buf, const size_t size);

/**
 * The name of a value.
 *
 * @param id: setting id, below SETTING_COUNT.
 * @param index: of the value, 0 for the minimum.
 * @param buf: filled with the name, cut to the size.
 * @param size: bytes of buf, not 0.
 * @return false, with buf empty, when it has no name.
 */
bool settings_helpChoice(const uint16_t id, int64_t index, char *buf,
                         const size_t size);

/**
 * @param section: enum settingSection.
 * @return one line on what the section holds.
 */
const char *settings_sectionHelp(const uint8_t section);

/**
 * Find the setting of a menu entry: the first whose menu path ends with
 * the label and holds the menu, both ignoring case.
 *
 * @param menu: a part of the path, as "Display" or "Scan"; NULL: any.
 * @param label: the entry, as the menu shows it.
 * @return the enum settingId, or -ENOENT.
 */
int settings_helpFind(const char *menu, const char *label);

#ifdef __cplusplus
}
#endif

#endif // SETTINGS_HELP_H

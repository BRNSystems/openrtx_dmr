/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_HELP_H
#define SETTINGS_HELP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Between the parts of a menu path, as "Settings > Display > Timer".
#define HELP_PATH_SEPARATOR " > "

/**
 * What the settings file says about a setting in its comments, so that
 * the file can be edited in a plain text editor: where the setting is on
 * the radio, what it does and what its values mean.
 */
struct settingHelp {
    const char *where;   ///< Menu path and label on the LCD, NULL: none.
    const char *text;    ///< What it does, units; may hold '\n'.
    const char *choices; ///< Names of the values from the minimum, '|'
                         ///< between them; NULL for a plain number.
};

/**
 * @param id: setting id, below SETTING_COUNT.
 * @return its help; fields are NULL where there is nothing to say.
 */
const struct settingHelp *settings_help(const uint16_t id);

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

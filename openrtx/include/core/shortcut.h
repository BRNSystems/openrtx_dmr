/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHORTCUT_H
#define SHORTCUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the digits stand for, docs/specs/shortcuts.md: a text file with a
 * line `digit,kind,target` for each. The functions that take a file never
 * run on the rtx thread.
 */

#define SHORTCUT_FILE "/config/shortcuts.txt"
#define SHORTCUT_DIGITS 10U      ///< Digits that can have one.
#define SHORTCUT_TARGET_SIZE 32U ///< Bytes of a target, with the NUL.

/**
 * What a shortcut does.
 */
enum shortcutKind {
    SHORTCUT_NONE = 0,
    SHORTCUT_MENU,    ///< Open an entry of a menu.
    SHORTCUT_SETTING, ///< Show one setting.
    SHORTCUT_ACTION,  ///< An action of the F1 key.
    SHORTCUT_SCRIPT,  ///< Start a script.
    SHORTCUT_PROFILE, ///< Switch to a settings profile.
    SHORTCUT_KINDS,   ///< Number of kinds, not a kind.
};

/**
 * A shortcut.
 */
struct shortcut {
    uint8_t kind; ///< enum shortcutKind.
    char target[SHORTCUT_TARGET_SIZE];
};

/**
 * The shortcuts of all digits.
 */
struct shortcutList {
    struct shortcut digit[SHORTCUT_DIGITS]; ///< SHORTCUT_NONE without one.
    uint16_t skipped;                       ///< Lines of the file refused.
};

/**
 * @param kind: enum shortcutKind.
 * @return its name in the file, "" for none.
 */
const char *shortcut_kindName(const uint8_t kind);

/**
 * Take a line of the file.
 *
 * @param line: the line, changed.
 * @param digit: set to the digit.
 * @param shortcut: filled.
 * @return 0, 1 for a comment or an empty line, or -EINVAL.
 */
int shortcut_parseLine(char *line, uint8_t *digit, struct shortcut *shortcut);

/**
 * Read the file.
 *
 * @param list: filled with the shortcuts.
 * @return 0, also without a file, -ENOMEM or the file system's error.
 */
int shortcut_load(struct shortcutList *list);

/**
 * Write the file.
 *
 * @param list: the shortcuts; skipped is cleared once the file with the
 * refused lines is kept as a backup.
 * @return 0, -ENODEV without a volume, or the file system's error.
 */
int shortcut_save(struct shortcutList *list);

/**
 * Read the shortcut of one digit.
 *
 * @param digit: the digit.
 * @param shortcut: filled.
 * @return 0, -ENOENT if it has none, -ENOMEM or the file system's error.
 */
int shortcut_find(const uint8_t digit, struct shortcut *shortcut);

#ifdef __cplusplus
}
#endif

#endif // SHORTCUT_H

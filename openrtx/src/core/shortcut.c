/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/shortcut.h"
#include "core/config_file.h"
#include "core/csv.h"
#include "core/text_file.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_SIZE 80U
#define TMP_FILE "/config/shortcuts.tmp"

enum shortcutField {
    FIELD_DIGIT = 0,
    FIELD_KIND,
    FIELD_TARGET,
    FIELDS, ///< Number of fields, not a field.
};

static const char *const kindNames[SHORTCUT_KINDS] = {
    "", "menu", "setting", "action", "script", "profile",
};

static const char head[] =
    "# digit,kind,target: kind is menu, setting, action, script or profile\n";

const char *shortcut_kindName(const uint8_t kind)
{
    return (kind < SHORTCUT_KINDS) ? kindNames[kind] : "";
}

int shortcut_parseLine(char *line, uint8_t *digit, struct shortcut *shortcut)
{
    char *field[FIELDS];
    uint8_t kind = SHORTCUT_MENU;

    if ((line[0] == '\0') || (line[0] == '#'))
        return 1;
    if (csv_split(line, field, FIELDS) != FIELDS)
        return -EINVAL;

    const char *number = field[FIELD_DIGIT];
    const size_t len = strlen(field[FIELD_TARGET]);
    if ((number[0] < '0') || (number[0] > '9') || (number[1] != '\0')
        || (len == 0) || (len >= SHORTCUT_TARGET_SIZE))
        return -EINVAL;

    while ((kind < SHORTCUT_KINDS)
           && (strcmp(field[FIELD_KIND], kindNames[kind]) != 0))
        kind++;
    if (kind == SHORTCUT_KINDS)
        return -EINVAL;

    *digit = (uint8_t)(number[0] - '0');
    shortcut->kind = kind;
    memcpy(shortcut->target, field[FIELD_TARGET], len + 1);
    return 0;
}

static void takeLine(void *ctx, char *line, uint16_t lineNo)
{
    struct shortcutList *list = ctx;
    struct shortcut shortcut;
    uint8_t digit;

    (void)lineNo;
    const int ret = (line == NULL) ?
                      -EINVAL :
                      shortcut_parseLine(line, &digit, &shortcut);
    if (ret > 0)
        return;

    if ((ret == 0) && (list->digit[digit].kind == SHORTCUT_NONE))
        list->digit[digit] = shortcut;
    else
        list->skipped++;
}

int shortcut_load(struct shortcutList *list)
{
    char *line = malloc(LINE_SIZE);

    memset(list, 0, sizeof(*list));
    if (line == NULL)
        return -ENOMEM;

    const int ret = textFile_read(SHORTCUT_FILE, line, LINE_SIZE, takeLine,
                                  list);
    free(line);
    return (ret == -ENOENT) ? 0 : ret;
}

int shortcut_save(struct shortcutList *list)
{
    struct fsFile *file;
    char line[LINE_SIZE];
    char number[2] = { '\0', '\0' };

    int ret = textFile_create(&file, CONFIG_DIR, TMP_FILE);
    if (ret < 0)
        return ret;

    ret = textFile_put(file, head);
    for (uint8_t i = 0; (i < SHORTCUT_DIGITS) && (ret == 0); i++) {
        const struct shortcut *shortcut = &list->digit[i];
        if (shortcut->kind == SHORTCUT_NONE)
            continue;

        line[0] = '\0';
        number[0] = (char)('0' + i);
        // Each fits: a target is shorter than half a line
        csv_append(line, sizeof(line) - 1U, number);
        csv_append(line, sizeof(line) - 1U, kindNames[shortcut->kind]);
        csv_append(line, sizeof(line) - 1U, shortcut->target);
        strcat(line, "\n");
        ret = textFile_put(file, line);
    }

    return textFile_commitKeep(file, TMP_FILE, SHORTCUT_FILE, ret,
                               &list->skipped);
}

int shortcut_find(const uint8_t digit, struct shortcut *shortcut)
{
    struct shortcutList *list = malloc(sizeof(*list));

    if (list == NULL)
        return -ENOMEM;

    int ret = shortcut_load(list);
    if (ret == 0) {
        *shortcut = list->digit[digit];
        ret = (shortcut->kind == SHORTCUT_NONE) ? -ENOENT : 0;
    }
    free(list);
    return ret;
}

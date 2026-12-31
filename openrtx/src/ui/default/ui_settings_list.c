/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SETTINGS_FILE

#include <stdio.h>
#include <string.h>
#include "core/graphics.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_strings.h"

/*
 * A settings screen made from setting ids alone: the label is the end of
 * the setting's menu path in core/settings_help.c, the value its choice
 * name there or its number, and a change steps it within the range of
 * core/settings_table.c. The same texts as the settings file, so the two
 * cannot disagree.
 */

#define PATH_SEPARATOR "> "

static const uint16_t *listIds;
static uint8_t listCount;
static const ui_state_t *listState;

/*
 * The label of a setting: the last part of its menu path, else its name.
 */
static const char *label(const uint16_t id)
{
    const struct settingHelp *help = settings_help(id);

    if ((help == NULL) || (help->where == NULL))
        return settings_info(id)->name;

    const char *last = help->where;
    const char *next = strstr(last, PATH_SEPARATOR);
    while (next != NULL) {
        last = next + strlen(PATH_SEPARATOR);
        next = strstr(last, PATH_SEPARATOR);
    }

    return last;
}

/*
 * Copy the choice number index of a '|' separated list, or return false
 * if the list is shorter.
 */
static bool choiceName(char *buf, const uint8_t max_len, const char *choices,
                       int64_t index)
{
    while (index > 0) {
        choices = strchr(choices, '|');
        if (choices == NULL)
            return false;
        choices++;
        index--;
    }

    const char *end = strchr(choices, '|');
    const size_t len = (end != NULL) ? (size_t)(end - choices) :
                                       strlen(choices);
    snprintf(buf, max_len, "%.*s", (int)len, choices);
    return true;
}

void _ui_settingsListLabel(char *buf, uint8_t max_len, const uint16_t id)
{
    snprintf(buf, max_len, "%s", label(id));
}

int _ui_settingsListEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= listCount)
        return -1;

    snprintf(buf, max_len, "%s", label(listIds[index]));
    return 0;
}

/*
 * A secret string as asterisks, the typing cursor kept, OFF when empty.
 */
static void secretValue(char *buf, const uint8_t max_len, const char *text)
{
    size_t used = 0;

    if (text[0] == '\0') {
        snprintf(buf, max_len, "%s", currentLanguage->off);
        return;
    }

    for (; (text[used] != '\0') && (used + 1U < max_len); used++)
        buf[used] = (text[used] == '_') ? '_' : '*';
    buf[used] = '\0';
}

int _ui_settingsListText(char *buf, uint8_t max_len, const settings_t *settings,
                         const uint16_t id)
{
    int64_t value;

    if (settings_getNumber(settings, id, &value) < 0)
        return -1;

    const struct settingHelp *help = settings_help(id);
    const struct settingInfo *info = settings_info(id);
    const int64_t step = (info->step > 0) ? info->step : 1;
    if ((help == NULL) || (help->choices == NULL)
        || !choiceName(buf, max_len, help->choices, (value - info->min) / step))
        snprintf(buf, max_len, "%ld", (long)value);

    return 0;
}

int _ui_settingsListValue(char *buf, uint8_t max_len, const uint16_t id)
{
    return _ui_settingsListText(buf, max_len, &last_state.settings, id);
}

static int itemValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= listCount)
        return -1;

    const uint16_t id = listIds[index];
    if (_ui_settingsListValue(buf, max_len, id) < 0) {
        // A string: the text being typed while it is edited
        const char *text = (const char *)settings_getData(&last_state.settings,
                                                          id);
        const struct settingInfo *str = settings_info(id);
        if (listState->edit_mode && (index == listState->menu_selected))
            text = listState->new_callsign;
        if ((text == NULL) || (str->type != SETTING_STRING))
            text = "";
        if (str->flags & SETTING_SECRET)
            secretValue(buf, max_len, text);
        else
            snprintf(buf, max_len, "%.*s", (int)str->max, text);
    }

    return 0;
}

void _ui_settingsListChange(const uint16_t id, const bool up)
{
    int64_t value;

    if (settings_getNumber(&state.settings, id, &value) < 0)
        return;

    const struct settingInfo *info = settings_info(id);
    const int64_t step = (info->step > 0) ? info->step : 1;

    // Wrap at both ends; an erased field outside the range starts again
    if (up)
        value += step;
    else
        value -= step;
    if (value > info->max)
        value = info->min;
    else if (value < info->min)
        value = info->max - ((info->max - info->min) % step);

    settings_setNumber(&state.settings, id, value);
}

void _ui_drawSettingsList(ui_state_t *ui_state, const char *title,
                          const uint16_t *ids, const uint8_t count)
{
    listIds = ids;
    listCount = count;
    listState = ui_state;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", title);
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_settingsListEntryName, itemValue);
}

#endif // CONFIG_SETTINGS_FILE

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SHORTCUTS

#include "core/event.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/profile.h"
#include "core/script_run.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "core/shortcut.h"
#include "core/state.h"
#include "core/ui.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/*
 * Digit shortcuts, docs/specs/shortcuts.md: running them, Tools > More tools
 * > Shortcuts, and the page of one setting.
 */

#define NAMES_MAX 32U   ///< Scripts or profiles listed.
#define NOTICE_MS 2500  ///< A message stays that long.
#define NOTICE_SIZE 40U
#define JUMP_ROWS 10U   ///< Of '*' and '#' in a list of targets.
#define FIRST_ACTION 2U ///< After Default and None, enum keyAction.

enum shortcutView {
    VIEW_DIGITS = 0,
    VIEW_KIND,
    VIEW_TARGET,
};

/**
 * The tool, on the heap while it is open.
 */
struct shortcutTool {
    struct shortcutList list;
    char name[NAMES_MAX][SHORTCUT_TARGET_SIZE]; ///< Scripts or profiles.
    uint16_t setting[SETTING_COUNT];            ///< Those with a number.
    uint16_t settings;
    uint16_t names;
    uint16_t targets; ///< Rows of the list of targets.
    uint16_t target;  ///< The selected one.
    const char *note; ///< In place of the title until the next key.
    uint8_t digit;    ///< Selected digit.
    uint8_t kind;     ///< Selected enum shortcutKind.
    uint8_t view;     ///< enum shortcutView.
};

static struct shortcutTool *tool;
static char notice[NOTICE_SIZE]; ///< Over the screen, empty for none.
static long long noticeAt;       ///< Tick, ms.
static uint16_t shownSetting;    ///< On the page of one setting.

static const char *const kindLabels[SHORTCUT_KINDS] = {
    "No shortcut", "Menu", "Setting", "Action", "Script", "Profile",
};

/*
 * Running
 */

static void say(const char *what, const char *name)
{
    snprintf(notice, sizeof(notice), "%s%s", what, name);
    noticeAt = getTick();
}

bool _ui_shortcutTick(void)
{
    if ((notice[0] == '\0') || ((getTick() - noticeAt) < NOTICE_MS))
        return false;

    notice[0] = '\0';
    return true;
}

void _ui_drawShortcutNotice(void)
{
    if (notice[0] != '\0')
        _ui_drawNoticeBox(notice);
}

/*
 * The action of a name, 0 for none.
 */
static uint8_t findAction(const char *name)
{
    const char *choices = settings_help(SETTING_KEY_F1)->choices;
    char text[SHORTCUT_TARGET_SIZE];

    for (uint8_t i = FIRST_ACTION;
         _ui_settingsChoice(text, sizeof(text), choices, i); i++) {
        if (strcasecmp(text, name) == 0)
            return i;
    }

    return 0;
}

static void runSetting(const char *name)
{
    const uint16_t id = settings_find(name, strlen(name));
    int64_t value;

    if ((id == SETTING_COUNT)
        || (settings_getNumber(&state.settings, id, &value) < 0)
        || ((settings_info(id)->flags & SETTING_READ_ONLY) != 0)) {
        say("No setting ", name);
        return;
    }

    shownSetting = id;
    _ui_openFieldTool(&ui_settingTool);
}

static void runScript(const char *name)
{
    char path[sizeof(SCRIPT_DIR) + SHORTCUT_TARGET_SIZE + sizeof(SCRIPT_SUFFIX)];
    struct fsInfo info;

    snprintf(path, sizeof(path), "%s/%s%s", SCRIPT_DIR, name, SCRIPT_SUFFIX);
    if ((strlen(name) >= SCRIPT_NAME_SIZE) || (fs_stat(path, &info) < 0))
        say("No script ", name);
    else if (script_request(SCRIPT_ASK_START, name) < 0)
        say("Busy: ", name);
    else
        say("Script ", name);
}

static void runProfile(const char *name)
{
    if (rtx_isTransmitting()) {
        say("Not while sending", "");
        return;
    }

    settings_t *wanted = malloc(sizeof(*wanted));
    if (wanted == NULL) {
        say("No memory", "");
        return;
    }

    *wanted = state.settings;
    if (profile_read(name, wanted, NULL) < 0) {
        say("No profile ", name);
    } else {
        // The settings are locked while the UI thread handles a key
        const struct profileResult result = profile_apply(&state.settings,
                                                          wanted, false);
        ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0));
        noticeAt = getTick();
        if (result.left > 0)
            snprintf(notice, sizeof(notice), "%.*s: %u changed, %u not",
                     PROFILE_NAME_MAX, name, result.changed, result.left);
        else
            snprintf(notice, sizeof(notice), "%.*s: %u changed",
                     PROFILE_NAME_MAX, name, result.changed);
    }
    free(wanted);
}

bool _ui_shortcutRun(const uint8_t digit, bool *sync_rtx)
{
    struct shortcut shortcut;
    uint8_t action;

    if (shortcut_find(digit, &shortcut) < 0)
        return false;

    switch (shortcut.kind) {
        case SHORTCUT_MENU:
            if (!_ui_openMenuEntry(shortcut.target))
                say("No menu ", shortcut.target);
            break;
        case SHORTCUT_SETTING:
            runSetting(shortcut.target);
            break;
        case SHORTCUT_ACTION:
            action = findAction(shortcut.target);
            if (action == 0)
                say("No action ", shortcut.target);
            else
                _ui_runAction(action, sync_rtx);
            break;
        case SHORTCUT_SCRIPT:
            runScript(shortcut.target);
            break;
        default:
            runProfile(shortcut.target);
            break;
    }

    return true;
}

/*
 * The page of one setting
 */

static int settingEnter(void)
{
    return 0;
}

static bool settingKey(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & (KEY_ENTER | KEY_RIGHT | KEY_UP | KNOB_RIGHT))
        _ui_settingsListChange(shownSetting, true);
    else if (msg.keys & (KEY_LEFT | KEY_DOWN | KNOB_LEFT))
        _ui_settingsListChange(shownSetting, false);
    return true;
}

static void settingDraw(void)
{
    char text[SHORTCUT_TARGET_SIZE];

    _ui_settingsListLabel(text, sizeof(text), shownSetting);
    _ui_fieldTitle(text);
    _ui_settingsListValue(text, sizeof(text), shownSetting);
    _ui_printFitted(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_ACCENT), _ui_lineWidth(), "%s", text);
    _ui_fieldHint("Up, down: change");
}

const struct fieldTool ui_settingTool = {
    .name = "Setting",
    .enter = settingEnter,
    .key = settingKey,
    .draw = settingDraw,
};

/*
 * Giving them out
 */

static int enter(void)
{
    int64_t value;

    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    if (shortcut_load(&tool->list) < 0)
        tool->note = "Read failed";
    else if (tool->list.skipped > 0)
        tool->note = "Bad line in the file";

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if (((settings_info(id)->flags & SETTING_READ_ONLY) == 0)
            && (settings_getNumber(&state.settings, id, &value) == 0))
            tool->setting[tool->settings++] = id;
    }
    return 0;
}

static void leave(void)
{
    free(tool);
    tool = NULL;
}

static void listScripts(void)
{
    struct scriptInfo info;

    while ((tool->names < NAMES_MAX) && (script_list(tool->names, &info) == 0))
        strcpy(tool->name[tool->names++], info.name);
}

static void listProfiles(void)
{
    struct fsDir *dir;
    struct fsInfo info;

    if (fs_dirOpen(&dir, PROFILE_DIR) < 0)
        return;

    while ((tool->names < NAMES_MAX) && (fs_dirRead(dir, &info) > 0)) {
        if (profile_fromFile(tool->name[tool->names], info.name))
            tool->names++;
    }
    fs_dirClose(dir);
}

/*
 * The target of a row, false past the last one.
 */
static bool targetName(char *buf, const size_t size, const uint16_t index)
{
    switch (tool->kind) {
        case SHORTCUT_MENU: {
            const char *name = _ui_menuEntryName(index);
            if (name == NULL)
                return false;
            snprintf(buf, size, "%s", name);
            return true;
        }
        case SHORTCUT_SETTING:
            if (index >= tool->settings)
                return false;
            snprintf(buf, size, "%s",
                     settings_info(tool->setting[index])->name);
            return true;
        case SHORTCUT_ACTION:
            return _ui_settingsChoice(buf, (uint8_t)size,
                                      settings_help(SETTING_KEY_F1)->choices,
                                      index + FIRST_ACTION);
        default:
            if (index >= tool->names)
                return false;
            snprintf(buf, size, "%s", tool->name[index]);
            return true;
    }
}

static void store(void)
{
    tool->view = VIEW_DIGITS;
    if (shortcut_save(&tool->list) < 0)
        tool->note = "Write failed";
}

static void openTargets(void)
{
    const struct shortcut *old = &tool->list.digit[tool->digit];
    char name[SHORTCUT_TARGET_SIZE];

    tool->names = 0;
    if (tool->kind == SHORTCUT_SCRIPT)
        listScripts();
    else if (tool->kind == SHORTCUT_PROFILE)
        listProfiles();

    tool->target = 0;
    tool->targets = 0;
    while (targetName(name, sizeof(name), tool->targets)) {
        if ((old->kind == tool->kind) && (strcmp(name, old->target) == 0))
            tool->target = tool->targets;
        tool->targets++;
    }

    if (tool->targets == 0)
        tool->note = "There are none";
    else
        tool->view = VIEW_TARGET;
}

static void kindKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC) {
        tool->view = VIEW_DIGITS;
    } else if ((msg.keys & KEY_ENTER) == 0) {
        tool->kind = _ui_fieldMove(tool->kind, SHORTCUT_KINDS, msg);
    } else if (tool->kind == SHORTCUT_NONE) {
        tool->list.digit[tool->digit].kind = SHORTCUT_NONE;
        store();
    } else {
        openTargets();
    }
}

static void targetKey(const kbd_msg_t msg)
{
    const uint16_t count = tool->targets;
    struct shortcut *shortcut = &tool->list.digit[tool->digit];

    if (msg.keys & KEY_ESC) {
        tool->view = VIEW_KIND;
    } else if (msg.keys & KEY_ENTER) {
        shortcut->kind = tool->kind;
        targetName(shortcut->target, sizeof(shortcut->target), tool->target);
        store();
    } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        tool->target = (uint16_t)((tool->target + count - 1U) % count);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        tool->target = (uint16_t)((tool->target + 1U) % count);
    } else if (msg.keys & KEY_STAR) {
        tool->target = (tool->target < JUMP_ROWS) ? 0 :
                                                    tool->target - JUMP_ROWS;
    } else if (msg.keys & KEY_HASH) {
        tool->target = ((tool->target + JUMP_ROWS) < count) ?
                           tool->target + JUMP_ROWS :
                           count - 1U;
    }
}

static bool digitsKey(const kbd_msg_t msg)
{
    struct shortcut *shortcut = &tool->list.digit[tool->digit];

    if (msg.keys & KEY_ESC)
        return false;

    if (input_isNumberPressed(msg)) {
        tool->digit = input_getPressedNumber(msg);
    } else if (msg.keys & KEY_ENTER) {
        tool->kind = (shortcut->kind != SHORTCUT_NONE) ? shortcut->kind :
                                                         SHORTCUT_MENU;
        tool->view = VIEW_KIND;
    } else if (msg.keys & KEY_HASH) {
        if (shortcut->kind != SHORTCUT_NONE) {
            shortcut->kind = SHORTCUT_NONE;
            store();
        }
    } else {
        tool->digit = _ui_fieldMove(tool->digit, SHORTCUT_DIGITS, msg);
    }

    return true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if ((msg.keys == 0) || (msg.long_press && !(msg.keys & KEY_ESC)))
        return true;

    tool->note = NULL;
    switch (tool->view) {
        case VIEW_KIND:
            kindKey(msg);
            break;
        case VIEW_TARGET:
            targetKey(msg);
            break;
        default:
            return digitsKey(msg);
    }

    return true;
}

static void digitRow(const size_t index, char *left, char *right,
                     const size_t size)
{
    const struct shortcut *shortcut = &tool->list.digit[index];

    if (shortcut->kind == SHORTCUT_NONE) {
        snprintf(left, size, "%u", (unsigned int)index);
        return;
    }
    snprintf(left, size, "%u %s", (unsigned int)index, shortcut->target);
    snprintf(right, size, "%s", shortcut_kindName(shortcut->kind));
}

static void kindRow(const size_t index, char *left, char *right,
                    const size_t size)
{
    (void)right;
    snprintf(left, size, "%s", kindLabels[index]);
}

static void targetRow(const size_t index, char *left, char *right,
                      const size_t size)
{
    if (tool->kind == SHORTCUT_SETTING) {
        const uint16_t id = tool->setting[index];
        _ui_settingsListLabel(left, (uint8_t)size, id);
        snprintf(right, size, "%s", settings_sectionName(settings_section(id)));
        return;
    }

    targetName(left, size, (uint16_t)index);
}

static void draw(void)
{
    char title[SHORTCUT_TARGET_SIZE];

    snprintf(title, sizeof(title), "Digit %u: %s", tool->digit,
             kindLabels[tool->kind]);
    switch (tool->view) {
        case VIEW_KIND:
            title[7] = '\0';
            _ui_fieldList((tool->note != NULL) ? tool->note : title,
                          SHORTCUT_KINDS, tool->kind, kindRow);
            break;
        case VIEW_TARGET:
            _ui_fieldList(title, tool->targets, tool->target, targetRow);
            break;
        default:
            _ui_fieldList((tool->note != NULL) ? tool->note :
                                                 ui_shortcutTool.name,
                          SHORTCUT_DIGITS, tool->digit, digitRow);
            break;
    }
}

const struct fieldTool ui_shortcutTool = {
    .name = "Shortcuts",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_SHORTCUTS

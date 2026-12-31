/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PROFILES

#include "core/event.h"
#include "core/file_job.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/profile.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/text_edit.h"
#include "core/ui.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Profiles, docs/specs/settings-profiles.md.
 */

#define PROFILES_MAX 16U      ///< In the list.
#define SAVE_STACK_SIZE 3072U ///< As that of the settings file.
#define KEY_HASH_INDEX 11     ///< input_getPressedChar() of '#'.
#define NOTE_SIZE 32U
#define VALUE_SIZE 14U        ///< Characters of a value in a row, and a NUL.

/// Symbols of each key, by input_getPressedChar(): the digits, then '*'.
static const char *const letters[] = {
    "0",    "1",     "abc2", "def3",  "ghi4", "jkl5",
    "mno6", "pqrs7", "tuv8", "wxyz9", "-_",
};

enum profileView {
    VIEW_LIST = 0,
    VIEW_TYPE,      ///< A name is typed.
    VIEW_CHANGES,   ///< What the selected one would change.
    VIEW_OVERWRITE, ///< Asking.
    VIEW_DELETE,    ///< Asking.
};

/**
 * A save in its thread, on the heap meanwhile.
 */
struct profileSave {
    settings_t settings;
    char name[PROFILE_NAME_MAX + 1];
    int ret;
};

/**
 * The tool, on the heap while it is open.
 */
struct profileTool {
    char name[PROFILES_MAX][PROFILE_NAME_MAX + 1];
    settings_t wanted;               ///< Of the profile looked at.
    uint16_t changed[SETTING_COUNT]; ///< Ids of what differs.
    uint16_t changes;                ///< How many.
    uint16_t asked;                  ///< Of those, to be asked for.
    struct textEdit edit;
    char typed[PROFILE_NAME_MAX + 1];
    char note[NOTE_SIZE]; ///< In place of the title until the next key.
    uint8_t count;
    uint8_t selected;
    uint8_t row;  ///< Selected change.
    uint8_t view; ///< enum profileView.
};

static struct profileTool *tool;
static struct fileJob job;
static struct profileSave *saving; ///< While the job is active.

static void note(const char *text)
{
    snprintf(tool->note, sizeof(tool->note), "%s", text);
}

/*
 * List the profiles by name, with one of them selected.
 */
static void readList(const char *select)
{
    struct fsDir *dir;
    struct fsInfo info;
    char name[PROFILE_NAME_MAX + 1];

    tool->count = 0;
    if (fs_dirOpen(&dir, PROFILE_DIR) == 0) {
        while ((tool->count < PROFILES_MAX) && (fs_dirRead(dir, &info) > 0)) {
            if ((info.type != FS_TYPE_FILE)
                || !profile_fromFile(name, info.name))
                continue;

            uint8_t at = tool->count++;
            for (; (at > 0) && (strcmp(tool->name[at - 1U], name) > 0); at--)
                memcpy(tool->name[at], tool->name[at - 1U], sizeof(name));
            memcpy(tool->name[at], name, sizeof(name));
        }
        fs_dirClose(dir);
    }

    if (tool->selected >= tool->count)
        tool->selected = 0;
    for (uint8_t i = 0; (select != NULL) && (i < tool->count); i++) {
        if (strcmp(tool->name[i], select) == 0)
            tool->selected = i;
    }
}

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    readList(NULL);
    return 0;
}

/*
 * Saving, in a thread of its own
 */

static void saveCopy(void)
{
    saving->ret = profile_save(saving->name, &saving->settings);
}

static void finishSave(void)
{
    if (saving == NULL)
        return;

    fileJob_join(&job);
    if (saving->ret == 0) {
        snprintf(tool->note, sizeof(tool->note), "Saved %s", saving->name);
        readList(saving->name);
    } else {
        note("Not saved");
    }
    free(saving);
    saving = NULL;
}

static void save(const char *name)
{
    tool->view = VIEW_LIST;
    if (rtx_isTransmitting()) {
        note("Not while sending");
        return;
    }

    saving = malloc(sizeof(*saving));
    if (saving == NULL) {
        note("No memory");
        return;
    }

    saving->settings = state.settings;
    snprintf(saving->name, sizeof(saving->name), "%s", name);
    note("Saving...");
    if (!fileJob_start(&job, "profile", saveCopy, SAVE_STACK_SIZE)) {
        saveCopy();
        finishSave();
    }
}

static void leave(void)
{
    if (tool == NULL)
        return;

    finishSave();
    free(tool);
    tool = NULL;
}

static bool tick(void)
{
    if ((saving == NULL) || !fileJob_isDone(&job))
        return false;

    finishSave();
    return true;
}

/*
 * Compare the selected profile with the settings in use.
 */
static void compare(void)
{
    tool->changes = 0;
    tool->asked = 0;
    tool->row = 0;
    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if (!profile_differs(id, &state.settings, &tool->wanted))
            continue;

        tool->changed[tool->changes++] = id;
        if (profile_asks(id, &tool->wanted))
            tool->asked++;
    }
}

static void openChanges(void)
{
    struct textReport report;

    tool->wanted = state.settings;
    if (profile_read(tool->name[tool->selected], &tool->wanted, &report) < 0) {
        note("Read failed");
        return;
    }

    compare();
    if (report.skipped > 0)
        note("Bad line in the file");
    if (tool->changes == 0)
        note("Nothing differs");
    else
        tool->view = VIEW_CHANGES;
}

static void switchTo(const bool all)
{
    if (rtx_isTransmitting()) {
        note("Not while sending");
        return;
    }

    // The settings are locked while the UI thread handles a key
    const struct profileResult result = profile_apply(&state.settings,
                                                      &tool->wanted, all);
    ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0));
    if (result.left > 0)
        snprintf(tool->note, sizeof(tool->note), "%u changed, %u not",
                 result.changed, result.left);
    else
        snprintf(tool->note, sizeof(tool->note), "%u changed", result.changed);
    tool->view = VIEW_LIST;
}

/*
 * Keys
 */

static void typeKey(const kbd_msg_t msg)
{
    struct textEdit *edit = &tool->edit;

    if (msg.keys & KEY_ESC) {
        if ((edit->len == 0) || msg.long_press)
            tool->view = VIEW_LIST;
        else
            textedit_backspace(edit);
        return;
    }
    if (msg.long_press)
        return;

    if (msg.keys & KEY_ENTER) {
        if (edit->len > 0)
            save(tool->typed);
    } else if (msg.keys & (KEY_DOWN | KEY_RIGHT)) {
        // The next letter is on the same key
        textedit_commit(edit);
    } else if (input_isCharPressed(msg)) {
        const uint8_t pressed = input_getPressedChar(msg);
        if (pressed < KEY_HASH_INDEX)
            textedit_tap(edit, pressed, letters[pressed], getTick(),
                         input_longPressMs());
    }
}

static void changesKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC) {
        tool->view = VIEW_LIST;
    } else if (msg.keys & KEY_ENTER) {
        switchTo(false);
    } else if (msg.keys & KEY_HASH) {
        switchTo(true);
    } else {
        tool->row = _ui_fieldMove(tool->row, tool->changes, msg);
    }
}

static void askKey(const kbd_msg_t msg)
{
    const char *name = tool->name[tool->selected];

    if (msg.keys & KEY_ESC) {
        tool->view = VIEW_LIST;
    } else if (msg.keys & KEY_ENTER) {
        if (tool->view == VIEW_OVERWRITE) {
            save(name);
            return;
        }
        note((profile_remove(name) == 0) ? "Deleted" : "Not deleted");
        tool->view = VIEW_LIST;
        readList(NULL);
    }
}

static bool listKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC)
        return false;
    if (msg.long_press)
        return true;

    if (msg.keys & KEY_STAR) {
        if (tool->count == PROFILES_MAX) {
            note("List is full");
            return true;
        }
        tool->typed[0] = '\0';
        textedit_init(&tool->edit, tool->typed, 0, PROFILE_NAME_MAX);
        tool->view = VIEW_TYPE;
    } else if (tool->count > 0) {
        tool->selected = _ui_fieldMove(tool->selected, tool->count, msg);
        if (msg.keys & KEY_ENTER)
            openChanges();
        else if (msg.keys & KEY_0)
            tool->view = VIEW_OVERWRITE;
        else if (msg.keys & KEY_9)
            tool->view = VIEW_DELETE;
    }

    return true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    // The names change when the save ends
    if ((msg.keys == 0) || (saving != NULL))
        return true;

    tool->note[0] = '\0';
    switch (tool->view) {
        case VIEW_TYPE:
            typeKey(msg);
            break;
        case VIEW_CHANGES:
            changesKey(msg);
            break;
        case VIEW_OVERWRITE:
        case VIEW_DELETE:
            askKey(msg);
            break;
        default:
            return listKey(msg);
    }

    return true;
}

/*
 * Drawing
 */

static void listRow(const size_t index, char *left, char *right,
                    const size_t size)
{
    (void)right;
    snprintf(left, size, "%s", tool->name[index]);
}

static void valueText(char *buf, const settings_t *settings, const uint16_t id)
{
    if (_ui_settingsListText(buf, VALUE_SIZE, settings, id) < 0)
        snprintf(buf, VALUE_SIZE, "%s",
                 (const char *)settings_getData(settings, id));
}

static void changeRow(const size_t index, char *left, char *right,
                      const size_t size)
{
    const uint16_t id = tool->changed[index];
    const bool asks = profile_asks(id, &tool->wanted);
    char now[VALUE_SIZE];
    char wanted[VALUE_SIZE];
    char name[VALUE_SIZE + 6U];

    _ui_settingsListLabel(name, sizeof(name), id);
    valueText(now, &last_state.settings, id);
    valueText(wanted, &tool->wanted, id);
    snprintf(left, size, "%s%s", asks ? "! " : "", name);
    snprintf(right, size, "%s>%s", now, wanted);
}

static void drawChanges(void)
{
    char title[NOTE_SIZE];

    if (tool->note[0] != '\0')
        snprintf(title, sizeof(title), "%s", tool->note);
    else if (tool->asked > 0)
        snprintf(title, sizeof(title), "%u change%s, %u need #", tool->changes,
                 (tool->changes == 1) ? "" : "s",
                 tool->asked);
    else
        snprintf(title, sizeof(title), "%u change%s", tool->changes,
                 (tool->changes == 1) ? "" : "s");
    _ui_fieldList(title, tool->changes, tool->row, changeRow);
}

static void drawAsk(const char *title, const char *what)
{
    char text[64];

    snprintf(text, sizeof(text), "%s\n%s\nEnter yes, Esc no",
             tool->name[tool->selected], what);
    _ui_fieldTitle(title);
    _ui_fieldText(text);
}

static void drawList(void)
{
    const char *title = (tool->note[0] != '\0') ? tool->note :
                                                  ui_profileTool.name;

    if (tool->count > 0) {
        _ui_fieldList(title, tool->count, tool->selected, listRow);
        return;
    }

    _ui_fieldTitle(title);
    _ui_fieldText("* saves the settings\nunder a name");
}

static void draw(void)
{
    switch (tool->view) {
        case VIEW_TYPE:
            _ui_fieldTitle("Name of the profile");
            gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                      theme_color(THEME_ACCENT), "%s_", tool->typed);
            _ui_fieldHint("Ent save, Esc delete");
            break;
        case VIEW_CHANGES:
            drawChanges();
            break;
        case VIEW_OVERWRITE:
            drawAsk("Overwrite?", "by the settings now");
            break;
        case VIEW_DELETE:
            drawAsk("Delete?", "for good");
            break;
        default:
            drawList();
            break;
    }
}

const struct fieldTool ui_profileTool = {
    .name = "Profiles",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_PROFILES

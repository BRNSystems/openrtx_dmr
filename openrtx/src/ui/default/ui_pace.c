/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_EMCOM

#include "core/graphics.h"
#include "core/pace.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Tools > More tools > PACE plan, docs/specs/emcom.md.
 */

#define SPEECH_SIZE 100U ///< The name of a way, where and its note.

/**
 * The tool, on the heap while it is open.
 */
struct paceTool {
    struct pacePlan plan;
    const char *message;      ///< Instead of the list, NULL for none.
    const char *note;         ///< In place of the title until the next key.
    uint8_t selected;
    bool detail;              ///< One way is shown.
    char speech[SPEECH_SIZE]; ///< Read aloud: it has to stay meanwhile.
};

static struct paceTool *tool;

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    const int ret = pace_load(&tool->plan);
    if (ret == -ENOENT)
        tool->message = "No " PACE_FILE;
    else if (ret < 0)
        tool->message = "Read failed";
    else if (tool->plan.skipped > 0)
        tool->note = "Bad line in the file";
    return 0;
}

static void leave(void)
{
    if (tool == NULL)
        return;

    vp_flush();
    free(tool);
    tool = NULL;
}

bool _ui_paceOpen(void)
{
    return tool != NULL;
}

static const struct paceEntry *selectedEntry(void)
{
    return &tool->plan.entry[tool->selected];
}

static void readAloud(void)
{
#ifdef CONFIG_VOICE_WORDS
    const struct paceEntry *entry = selectedEntry();

    vp_flush();
    snprintf(tool->speech, sizeof(tool->speech), "%s\n%s\n%s",
             pace_name(tool->selected),
             (entry->where[0] != '\0') ? entry->where : "None", entry->note);
    vp_readText(tool->speech);
#endif
}

static void tune(bool *home)
{
    const struct paceEntry *entry = selectedEntry();

    if (entry->where[0] == '\0') {
        tool->note = "Not planned";
        return;
    }

    const int ret = _ui_tuneTarget(entry->where, home);
    if (ret == -ENOENT)
        tool->note = "No such channel";
    else if (ret == -ERANGE)
        tool->note = "Not in our bands";
    else if (ret < 0)
        tool->note = "Out of memory";
}

static bool key(const kbd_msg_t msg, bool *home)
{
    if (msg.keys == 0)
        return true;

    tool->note = NULL;
    if (msg.keys & KEY_ESC) {
        const bool stay = tool->detail;
        tool->detail = false;
        return stay;
    }
    if ((tool->message != NULL) || msg.long_press)
        return true;

    tool->selected = _ui_fieldMove(tool->selected, PACE_WAYS, msg);
    if (msg.keys & KEY_F1) {
        if (vp_isPlaying())
            vp_flush();
        else
            readAloud();
    } else if ((msg.keys & KEY_ENTER) && tool->detail) {
        tune(home);
    } else if (msg.keys & KEY_ENTER) {
        tool->detail = true;
        if (state.settings.vpLevel >= vpMedium)
            readAloud();
    }

    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    const struct paceEntry *entry = &tool->plan.entry[index];

    (void)right;
    snprintf(left, size, "%c  %s", pace_name((uint8_t)index)[0],
             (entry->where[0] != '\0') ? entry->where : "-");
}

static void drawDetail(void)
{
    const struct paceEntry *entry = selectedEntry();

    _ui_fieldTitle((tool->note != NULL) ? tool->note :
                                          pace_name(tool->selected));
    _ui_printFitted(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_ACCENT), _ui_lineWidth(), "%s",
                    (entry->where[0] != '\0') ? entry->where : "Not planned");
    _ui_fieldText(entry->note);
    _ui_fieldHint("Ent tunes, F1 reads");
}

static void draw(void)
{
    const char *title = (tool->note != NULL) ? tool->note : ui_paceTool.name;

    if (tool->message != NULL)
        _ui_fieldMessage(title, tool->message);
    else if (tool->detail)
        drawDetail();
    else
        _ui_fieldList(title, PACE_WAYS, tool->selected, row);
}

const struct fieldTool ui_paceTool = {
    .name = "PACE plan",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_EMCOM

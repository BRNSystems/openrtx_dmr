/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_TOTP

#include "core/graphics.h"
#include "core/state.h"
#include "core/totp.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > One-time codes, docs/specs/one-time-codes.md.
 */

#define TEXT_SIZE 24

/**
 * The tool, on the heap while it is open.
 */
struct totpTool {
    struct totpList list;
    const char *message; ///< Instead of the list, NULL for none.
    uint32_t shownTime;  ///< Second drawn last.
    uint8_t selected;
    bool agreed;         ///< The warning was read.
    bool detail;         ///< A code is shown.
};

static struct totpTool *tool;

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    const int ret = totp_load(&tool->list);
    if (ret == -ENOENT)
        tool->message = "No " TOTP_FILE;
    else if (ret < 0)
        tool->message = "Read failed";
    else if (tool->list.count == 0)
        tool->message = "No key in the file";
    return 0;
}

static void leave(void)
{
    if (tool == NULL)
        return;

    // The keys do not stay in the memory given back
    volatile uint8_t *bytes = (volatile uint8_t *)tool;
    for (size_t i = 0; i < sizeof(*tool); i++)
        bytes[i] = 0;
    free(tool);
    tool = NULL;
}

/*
 * The time of the GPS while it has a fix, else the clock of the radio.
 */
static uint32_t now(const state_t *from, bool *isGps)
{
    const gps_t *gps = &from->gps_data;

    *isGps = gps_hasPosition(gps) && (gps->timestamp.month != 0);
    return _ui_fieldClock(*isGps ? &gps->timestamp : &from->time);
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC) {
        const bool stay = tool->detail;
        tool->detail = false;
        return stay;
    }

    if (tool->message != NULL)
        return true;

    if (!tool->agreed) {
        tool->agreed = (msg.keys & KEY_ENTER) != 0;
        return true;
    }

    tool->selected = _ui_fieldMove(tool->selected, tool->list.count, msg);
    if (msg.keys & KEY_ENTER)
        tool->detail = true;
    return true;
}

static bool tick(void)
{
    bool isGps;
    const uint32_t time = now(&state, &isGps);

    if (!tool->detail || (time == tool->shownTime))
        return false;

    tool->shownTime = time;
    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    (void)right;
    snprintf(left, size, "%s", tool->list.entry[index].name);
}

static void drawLine(const uint8_t line, const color_t color, const char *text)
{
    point_t pos = layout.line1_pos;

    pos.y += (int16_t)(line * layout.menu_h);
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_CENTER, color,
                    _ui_lineWidth(), "%s", text);
}

static void drawWarning(void)
{
    static const char *const lines[] = {
        "Who can read the",
        "files of this radio",
        "has these keys.",
        "A PIN is no help.",
        "",
        "Ent goes on",
    };

    _ui_fieldTitle("Not protected");
    for (uint8_t i = 0; i < (sizeof(lines) / sizeof(lines[0])); i++)
        drawLine(i, theme_color(THEME_TEXT), lines[i]);
}

static void drawCode(void)
{
    const struct totpEntry *entry = &tool->list.entry[tool->selected];
    char code[TOTP_CODE_SIZE];
    char text[TEXT_SIZE];
    bool isGps;
    const uint32_t time = now(&last_state, &isGps);

    _ui_fieldTitle(entry->name);
    if (time == 0) {
        drawLine(2, theme_color(THEME_TEXT), "Set the clock");
        return;
    }

    const uint32_t left = totp_code(entry, time, code);
    const int half = entry->digits / 2;
    snprintf(text, sizeof(text), "%.*s %s", half, code, code + half);
    gfx_print(layout.line2_pos, FONT_SIZE_16PT, TEXT_ALIGN_CENTER,
              theme_color(THEME_ACCENT), "%s", text);
    snprintf(text, sizeof(text), "%lu s left", (unsigned long)left);
    drawLine(3, theme_color(THEME_TEXT), text);
    drawLine(5, theme_color(isGps ? THEME_DIM : THEME_WARNING),
             isGps ? "GPS time" : "Time of the radio");
}

static void draw(void)
{
    if (tool->message != NULL)
        _ui_fieldMessage(ui_totpTool.name, tool->message);
    else if (!tool->agreed)
        drawWarning();
    else if (tool->detail)
        drawCode();
    else
        _ui_fieldList(ui_totpTool.name, tool->list.count, tool->selected, row);
}

const struct fieldTool ui_totpTool = {
    .name = "One-time codes",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_TOTP

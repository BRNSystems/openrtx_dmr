/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CONVERTER

#include "core/converter.h"
#include "core/graphics.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Converter, docs/specs/converter.md.
 */

#define ENTRY_SIZE 13U ///< "-100000.0000" and its NUL.

/**
 * Rows of the screen.
 */
enum converterRow {
    ROW_USE = 0,
    ROW_OFFSET,
    ROW_TX,
    ROW_SHOWN, ///< The frequency at the antenna.
    ROW_TUNED, ///< That of the radio.
    ROWS,      ///< Number of rows, not a row.
};

/**
 * The tool, on the heap while it is open.
 */
struct converterTool {
    char entry[ENTRY_SIZE]; ///< Typed.
    const char *note;       ///< In place of the title until the next key.
    uint8_t selected;
    bool editing;           ///< The offset is being typed.
};

static struct converterTool *tool;

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    return (tool == NULL) ? -ENOMEM : 0;
}

static void leave(void)
{
    free(tool);
    tool = NULL;
}

static void saveEntry(void)
{
    int32_t offset;

    if (converter_parse(tool->entry, &offset) < 0) {
        tool->note = "Not an offset";
        return;
    }

    state.settings.converterOffset = offset;
    state.settings.converterOn = (offset != 0);
    tool->editing = false;
}

static void changeSign(const size_t length)
{
    if (tool->entry[0] == '-') {
        memmove(tool->entry, tool->entry + 1, length);
    } else if (length < (ENTRY_SIZE - 1U)) {
        memmove(tool->entry + 1, tool->entry, length + 1U);
        tool->entry[0] = '-';
    }
}

static void editKey(const kbd_msg_t msg)
{
    const size_t length = strlen(tool->entry);
    char typed;

    if (msg.keys & KEY_ENTER) {
        saveEntry();
        return;
    }
    if (msg.keys & KEY_ESC) {
        if ((length == 0) || msg.long_press)
            tool->editing = false;
        else
            tool->entry[length - 1U] = '\0';
        return;
    }
    if (msg.keys & KEY_HASH) {
        changeSign(length);
        return;
    }

    if ((msg.keys & KEY_STAR) && (strchr(tool->entry, '.') == NULL))
        typed = '.';
    else if (input_isNumberPressed(msg))
        typed = (char)('0' + input_getPressedNumber(msg));
    else
        return;

    if (length < (ENTRY_SIZE - 1U)) {
        tool->entry[length] = typed;
        tool->entry[length + 1U] = '\0';
    }
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys == 0)
        return true;

    tool->note = NULL;
    if (tool->editing) {
        editKey(msg);
        return true;
    }

    if (msg.keys & KEY_ESC)
        return false;

    tool->selected = _ui_fieldMove(tool->selected, ROWS, msg);
    if ((msg.keys & KEY_ENTER) == 0)
        return true;

    switch (tool->selected) {
        case ROW_USE:
            state.settings.converterOn = !state.settings.converterOn;
            break;
        case ROW_OFFSET:
            tool->entry[0] = '\0';
            tool->editing = true;
            break;
        case ROW_TX:
            state.settings.converterTx = !state.settings.converterTx;
            break;
        default:
            break;
    }

    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    static const char *const names[ROWS] = {
        "Use", "Offset", "TX", "Shown", "Tuned",
    };
    const settings_t *settings = &last_state.settings;
    const freq_t rx = last_state.channel.rx_frequency;

    snprintf(left, size, "%s", names[index]);
    switch (index) {
        case ROW_USE:
            snprintf(right, size, "%s", settings->converterOn ? "on" : "off");
            break;
        case ROW_OFFSET:
            if (tool->editing)
                snprintf(right, size, "%s_", tool->entry);
            else
                converter_format(right, size,
                                 (int64_t)settings->converterOffset
                                     * CONVERTER_UNIT_HZ);
            break;
        case ROW_TX:
            snprintf(right, size, "%s",
                     settings->converterTx ? "allowed" : "refused");
            break;
        case ROW_SHOWN:
            converter_label(right, size, settings, rx);
            break;
        default:
            converter_format(right, size, rx);
            break;
    }
}

static void draw(void)
{
    const char *title = ui_converterTool.name;

    if (tool->note != NULL)
        title = tool->note;
    else if (tool->editing)
        title = "MHz: * point  # minus";
    _ui_fieldList(title, ROWS, tool->selected, row);
}

const struct fieldTool ui_converterTool = {
    .name = "Converter",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_CONVERTER

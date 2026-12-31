/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/eventlog.h"
#include "core/graphics.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

static struct eventRecord *heard; ///< The list, on the heap while shown.
static size_t heardCount;         ///< Entries of the list.

static const char *modeName(const uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
        case OPMODE_DMR2:
            return "DMR";
        case OPMODE_M17:
            return "M17";
        case OPMODE_YSF:
            return "YSF";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_P25:
            return "P25";
        default:
            return "?";
    }
}

int _ui_lastHeardEnter(void)
{
    // A screen left without its exit (low battery) frees the list here
    free(heard);
    heard = malloc(EVENTLOG_HEARD_MAX * sizeof(struct eventRecord));
    if (heard == NULL)
        return -ENOMEM;

    heardCount = eventlog_lastHeard(heard, EVENTLOG_HEARD_MAX);
    return 0;
}

void _ui_lastHeardExit(void)
{
    free(heard);
    heard = NULL;
    heardCount = 0;
}

size_t _ui_lastHeardCount(void)
{
    return heardCount;
}

static int getEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= heardCount)
        return -1;

    // The source is NUL padded, not terminated when it fills the field
    sniprintf(buf, max_len, "%.*s", EVENTLOG_PARTY_LEN, heard[index].src);
    return 0;
}

static int getValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= heardCount)
        return -1;

    const struct eventRecord *rec = &heard[index];
    const uint32_t t = rec->time;

    if (t == 0)
        sniprintf(buf, max_len, "%s --:--", modeName(rec->mode));
    else
        sniprintf(buf, max_len, "%s %02lu:%02lu", modeName(rec->mode),
                  (unsigned long)((t >> 12) & 0x1F),
                  (unsigned long)((t >> 6) & 0x3F));
    return 0;
}

void _ui_drawLastHeard(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Last heard");

    if (heardCount == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Nobody yet");
        return;
    }

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, getEntry,
                          getValue);
}

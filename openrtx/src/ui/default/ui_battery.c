/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_BATTERY_LOG

#include "core/battery_log.h"
#include "core/graphics.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Tools > More tools > Battery, docs/specs/comfort.md.
 */

#define GRAPH_X 8
#define GRAPH_Y 48
#define GRAPH_WIDTH 144
#define GRAPH_HEIGHT 44
#define GRAPH_LABEL_Y (GRAPH_Y + GRAPH_HEIGHT + 10)
#define TEXT_FONT FONT_SIZE_6PT
#define MINUTES_PER_HOUR 60
#define LOW_PERCENT 20U

static struct batteryTrend *trend; ///< On the heap while it is open.

static int enter(void)
{
    trend = malloc(sizeof(*trend));

    return (trend == NULL) ? -ENOMEM : 0;
}

static void leave(void)
{
    free(trend);
    trend = NULL;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & KEY_ENTER)
        state.settings.batteryLog = !state.settings.batteryLog;
    return true;
}

static void drawGraph(void)
{
    static const point_t corner = { GRAPH_X - 1, GRAPH_Y - 1 };
    static const point_t left = { GRAPH_X, GRAPH_LABEL_Y };

    gfx_drawRect(corner, GRAPH_WIDTH + 2, GRAPH_HEIGHT + 2,
                 theme_color(THEME_DIM), false);
    // The newest on the right
    for (uint16_t x = 0; x < GRAPH_WIDTH; x++) {
        const size_t age = (x * (uint32_t)BATTERY_HISTORY) / GRAPH_WIDTH;
        if (age >= trend->count)
            break;

        const uint8_t percent = batteryTrend_sample(trend, age);
        const uint16_t height = (uint16_t)((percent * GRAPH_HEIGHT) / 100U);
        if (height == 0)
            continue;
        const point_t top = { (int16_t)(GRAPH_X + GRAPH_WIDTH - 1 - x),
                              (int16_t)(GRAPH_Y + GRAPH_HEIGHT - height) };
        gfx_drawRect(top, 1, height,
                     theme_color((percent > LOW_PERCENT) ? THEME_GOOD :
                                                           THEME_WARNING),
                     true);
    }
    gfx_print(left, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_DIM),
              "-24 h");
}

static void draw(void)
{
    const color_t color = theme_color(THEME_TEXT);

    batteryLog_get(trend);
    _ui_fieldTitle("Battery");

    const int left = batteryTrend_minutesLeft(trend);
    if (left >= 0)
        _ui_printFitted(layout.line1_pos, layout.menu_font, TEXT_ALIGN_LEFT,
                        color, _ui_lineWidth(), "About %d h %02d min left",
                        left / MINUTES_PER_HOUR, left % MINUTES_PER_HOUR);
    else
        _ui_printFitted(layout.line1_pos, layout.menu_font, TEXT_ALIGN_LEFT,
                        color, _ui_lineWidth(), "Time left: not known yet");

    drawGraph();
    _ui_printFitted(layout.bottom_pos, TEXT_FONT, TEXT_ALIGN_CENTER, color,
                    _ui_lineWidth(), "%u.%02u V  %u%%  Log %s",
                    last_state.v_bat / 1000U, (last_state.v_bat % 1000U) / 10U,
                    last_state.charge,
                    last_state.settings.batteryLog ? "on" : "off");
}

const struct fieldTool ui_batteryTool = {
    .name = "Battery",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_BATTERY_LOG

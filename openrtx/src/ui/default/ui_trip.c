/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#if defined(CONFIG_GPS) && defined(CONFIG_GPS_TRIP)

#include "core/gps_trip.h"
#include "core/graphics.h"
#include "core/state.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include <stdio.h>

/**
 * Rows of the screen.
 */
enum tripRow {
    ROW_DISTANCE = 0,
    ROW_MOVING,
    ROW_AVERAGE,
    ROW_TOP,
    ROW_CLIMB,
    ROW_DESCENT,
    ROW_COUNT,
};

static const char *const names[] = {
    [ROW_DISTANCE] = "Distance", [ROW_MOVING] = "Moving",
    [ROW_AVERAGE] = "Average",   [ROW_TOP] = "Top",
    [ROW_CLIMB] = "Climb",       [ROW_DESCENT] = "Descent",
};

BUILD_ASSERT(ARRAY_SIZE(names) == ROW_COUNT, everyTripRowHasAName);

static struct gpsTrip trip; ///< Figures drawn.
static bool resetting;      ///< The trip is about to be reset.

void _ui_tripEnter(ui_state_t *ui_state)
{
    resetting = false;
    ui_state->menu_selected = 0;
    state.ui_screen = GPS_TRIP;
}

void _ui_tripKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    uint8_t *selected = &ui_state->menu_selected;

    if (resetting) {
        if (msg.keys & KEY_ENTER)
            gpsTrip_reset();
        if (msg.keys & (KEY_ENTER | KEY_ESC))
            resetting = false;
        return;
    }

    if (msg.keys & KEY_ESC) {
        *selected = 0;
        state.ui_screen = MENU_GPS;
    } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        *selected = (*selected == 0) ? (ROW_COUNT - 1) : (*selected - 1);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        *selected = (*selected + 1) % ROW_COUNT;
    } else if (msg.keys & KEY_9) {
        resetting = true;
    }
}

static int rowName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ROW_COUNT)
        return -1;

    sniprintf(buf, max_len, "%s", names[index]);
    return 0;
}

static void formatDistance(char *buf, const size_t size, const uint32_t metres)
{
    sniprintf(buf, size, "%lu.%02lukm", (unsigned long)(metres / 1000U),
              (unsigned long)((metres % 1000U) / 10U));
}

static void formatTime(char *buf, const size_t size, const uint32_t seconds)
{
    sniprintf(buf, size, "%lu:%02lu:%02lu", (unsigned long)(seconds / 3600U),
              (unsigned long)((seconds / 60U) % 60U),
              (unsigned long)(seconds % 60U));
}

static int rowValue(char *buf, uint8_t max_len, uint8_t index)
{
    const unsigned long average = gpsTrip_average(&trip);

    switch (index) {
        case ROW_DISTANCE:
            formatDistance(buf, max_len, trip.distance);
            return 0;
        case ROW_MOVING:
            formatTime(buf, max_len, trip.moving);
            return 0;
        case ROW_AVERAGE:
            sniprintf(buf, max_len, "%lu.%lukm/h", average / 10U,
                      average % 10U);
            return 0;
        case ROW_TOP:
            sniprintf(buf, max_len, "%ukm/h", trip.topSpeed);
            return 0;
        case ROW_CLIMB:
            sniprintf(buf, max_len, "%lum", (unsigned long)trip.climb);
            return 0;
        case ROW_DESCENT:
            sniprintf(buf, max_len, "%lum", (unsigned long)trip.descent);
            return 0;
        default:
            return -1;
    }
}

void _ui_drawTrip(ui_state_t *ui_state)
{
    const color_t color = theme_color(THEME_TEXT);

    gpsTrip_get(&trip);
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color,
              resetting ? "Reset trip?" : "Trip");

    if (resetting) {
        gfx_print(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER, color,
                  "Enter resets");
        gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER, color,
                  "Esc keeps");
        return;
    }

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, rowName, rowValue);
}

#endif // CONFIG_GPS && CONFIG_GPS_TRIP

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#if defined(CONFIG_GPS) && defined(CONFIG_WAYPOINTS)

#include "core/gps.h"
#include "core/graphics.h"
#include "core/position.h"
#include "core/state.h"
#include "core/waypoints.h"
#include "ui/ui_default.h"
#include <stdio.h>
#include <string.h>

#define KM_FROM_M 10000U      ///< Distances from 10 km are shown in km.

static struct waypoints list; ///< The file, while the screen is shown.
static const char *message;   ///< Shown until the next key, NULL for none.
static bool deleting;         ///< The selected one is about to be deleted.
static bool renaming;         ///< A name is typed.
static char typed[WAYPOINT_NAME_SIZE]; ///< The name typed so far.

void _ui_waypointsMark(ui_state_t *ui_state)
{
    struct waypoint point;

    if (gps_hasPosition(&state.gps_data) == false)
        return;

    if (waypoints_mark(state.gps_data.latitude, state.gps_data.longitude,
                       &point)
        < 0)
        snprintf(ui_state->tripNote, sizeof(ui_state->tripNote), "Not saved");
    else
        snprintf(ui_state->tripNote, sizeof(ui_state->tripNote), "%s saved",
                 point.name);
}

void _ui_waypointsEnter(ui_state_t *ui_state)
{
    deleting = false;
    renaming = false;
    message = NULL;
    if (waypoints_load(&list) < 0)
        message = "Read failed";

    ui_state->menu_selected = 0;
    state.ui_screen = GPS_WAYPOINTS;
}

static void leave(ui_state_t *ui_state)
{
    waypoints_free(&list);
    ui_state->menu_selected = 0;
    state.ui_screen = MENU_GPS;
}

static void deleteKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    if ((msg.keys & (KEY_ENTER | KEY_ESC)) == 0)
        return;

    deleting = false;
    if (msg.keys & KEY_ESC)
        return;

    waypoints_remove(&list, ui_state->menu_selected);
    if (waypoints_save(&list) < 0)
        message = "Write failed";
    if ((ui_state->menu_selected > 0)
        && (ui_state->menu_selected >= list.count))
        ui_state->menu_selected--;
}

/*
 * Typing a name: an empty one keeps the old name.
 */
static void renameKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC) {
        renaming = false;
    } else if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(typed);
        renaming = false;
        if ((typed[0] == '\0') || (typed[0] == '_'))
            return;
        if (waypoints_rename(&list, ui_state->menu_selected, typed) < 0)
            message = "Not a name";
        else if (waypoints_save(&list) < 0)
            message = "Write failed";
    } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        _ui_textInputDel(typed);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(typed, sizeof(typed) - 1U, msg, false);
    }
}

/*
 * The trip line of the GPS screen leads to the waypoint.
 */
static void navigate(ui_state_t *ui_state)
{
    const struct waypoint *point = &list.point[ui_state->menu_selected];

    ui_state->tripLat = point->latitude;
    ui_state->tripLon = point->longitude;
    ui_state->tripSet = true;
    snprintf(ui_state->tripName, sizeof(ui_state->tripName), "%s", point->name);
    leave(ui_state);
}

static void startRename(void)
{
    _ui_textInputReset(typed, sizeof(typed));
    renaming = true;
}

void _ui_waypointsKey(ui_state_t *ui_state, const kbd_msg_t msg)
{
    if (msg.keys == 0)
        return;
    message = NULL;

    if (deleting) {
        deleteKey(ui_state, msg);
        return;
    }
    if (renaming) {
        renameKey(ui_state, msg);
        return;
    }

    if (msg.keys & KEY_ESC) {
        leave(ui_state);
        return;
    }

    if (list.count == 0)
        return;

    const uint8_t last = list.count - 1U;
    uint8_t *selected = &ui_state->menu_selected;
    if (msg.keys & (KEY_UP | KNOB_LEFT))
        *selected = (*selected == 0) ? last : (*selected - 1U);
    else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        *selected = (*selected >= last) ? 0 : (*selected + 1U);
    else if (msg.keys & KEY_9)
        deleting = true;
    else if (msg.keys & KEY_STAR)
        startRename();
    else if (msg.keys & KEY_ENTER)
        navigate(ui_state);
}

void _ui_waypointsDistance(char *buf, const size_t size, const uint32_t metres)
{
    if (metres < KM_FROM_M)
        snprintf(buf, size, "%lum", (unsigned long)metres);
    else
        snprintf(buf, size, "%lu.%lukm", (unsigned long)(metres / 1000U),
                 (unsigned long)((metres % 1000U) / 100U));
}

static int entryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= list.count)
        return -1;

    snprintf(buf, max_len, "%s", list.point[index].name);
    return 0;
}

static int entryValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= list.count)
        return -1;

    buf[0] = '\0';
    struct position here;
    if (position_get(&here, &last_state.gps_data, &last_state.settings)
        != POSITION_NONE) {
        const struct waypoint *point = &list.point[index];
        _ui_waypointsDistance(buf, max_len,
                              gps_distance(here.latitude, here.longitude,
                                           point->latitude, point->longitude));
    }

    return 0;
}

static void drawLine(const point_t pos, const char *text)
{
    gfx_print(pos, layout.menu_font, TEXT_ALIGN_CENTER, theme_color(THEME_TEXT),
              "%s", text);
}

void _ui_drawWaypoints(ui_state_t *ui_state)
{
    struct position here;
    const char *title = "Waypoints";

    if (position_get(&here, &last_state.gps_data, &last_state.settings)
        == POSITION_FIXED)
        title = "Waypoints, fixed";
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s",
              deleting ? "Delete?" : (renaming ? "New name" : title));

    if (message != NULL) {
        drawLine(layout.line2_pos, message);
    } else if (list.count == 0) {
        drawLine(layout.line1_pos, "No waypoints");
        drawLine(layout.line2_pos, "1 on the GPS");
        drawLine(layout.line3_pos, "screen adds one");
    } else if (deleting) {
        drawLine(layout.line1_pos, list.point[ui_state->menu_selected].name);
        drawLine(layout.line2_pos, "Enter deletes");
        drawLine(layout.line3_pos, "Esc keeps");
    } else if (renaming) {
        drawLine(layout.line1_pos, list.point[ui_state->menu_selected].name);
        drawLine(layout.line2_pos, typed);
        drawLine(layout.line3_pos, "Enter renames");
    } else {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, entryName,
                              entryValue);
    }
}

#endif // CONFIG_GPS && CONFIG_WAYPOINTS

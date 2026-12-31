/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#if defined(CONFIG_GPS) && defined(CONFIG_WAYPOINTS)

#include "core/bandplan.h"
#include "core/gps.h"
#include "core/graphics.h"
#include "core/position.h"
#include "core/repeaters.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

static struct repeaters *list; ///< While the screen is shown.
static const char *message;    ///< Instead of the list, NULL for none.
static bool fixed;             ///< Distances are from the fixed position.

static void look(void)
{
    // What the file leaves out: FM, no tones, the power of the VFO in use
    channel_t base = cps_getDefaultChannel();
    base.power = state.channel.power;

    message = NULL;
    if (list == NULL)
        list = malloc(sizeof(*list));
    if (list == NULL) {
        message = "Out of memory";
        return;
    }

    list->count = 0;
    struct position here;
    const uint8_t source = position_get(&here, &state.gps_data,
                                        &state.settings);
    fixed = source == POSITION_FIXED;
    if (source == POSITION_NONE) {
        message = "No position";
        return;
    }

    const int ret = repeaters_nearest(here.latitude, here.longitude, &base,
                                      list);
    if (ret == -ENOENT)
        message = "No repeaters.csv";
    else if (ret == -EINVAL)
        message = "Bad first line";
    else if (ret < 0)
        message = "Read failed";
    else if (list->count == 0)
        message = "None in the file";
}

void _ui_repeatersEnter(ui_state_t *ui_state)
{
    look();
    ui_state->menu_selected = 0;
    state.ui_screen = GPS_REPEATERS;
}

static void leave(ui_state_t *ui_state)
{
    free(list);
    list = NULL;
    ui_state->menu_selected = 0;
    state.ui_screen = MENU_GPS;
}

static void tune(ui_state_t *ui_state, bool *sync_rtx)
{
    channel_t ch = list->entry[ui_state->menu_selected].channel;

#ifdef CONFIG_BANDPLAN
    if (ch.tx_frequency == 0)
        ch.tx_frequency = ch.rx_frequency
                        + bandplan_shift(ch.rx_frequency,
                                         state.settings.bandplan_region);
#endif
    if (ch.tx_frequency == 0)
        ch.tx_frequency = ch.rx_frequency;

    if (!_ui_tuneVfo(&ch, sync_rtx)) {
        message = "Not in our bands";
        return;
    }

    leave(ui_state);
    state.ui_screen = MAIN_VFO;
}

/*
 * The trip line of the GPS screen leads to the repeater.
 */
static void navigate(ui_state_t *ui_state)
{
    const struct repeater *rep = &list->entry[ui_state->menu_selected];

    ui_state->tripLat = rep->latitude;
    ui_state->tripLon = rep->longitude;
    ui_state->tripSet = true;
    snprintf(ui_state->tripName, sizeof(ui_state->tripName), "%.*s",
             (int)sizeof(ui_state->tripName) - 1, rep->channel.name);
    leave(ui_state);
}

void _ui_repeatersKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.keys == 0)
        return;

    if (msg.keys & KEY_ESC) {
        leave(ui_state);
        return;
    }

    if (msg.keys & KEY_4) {
        ui_state->menu_selected = 0;
        look();
        return;
    }

    if ((list == NULL) || (list->count == 0))
        return;

    message = NULL;
    const uint8_t last = list->count - 1U;
    uint8_t *selected = &ui_state->menu_selected;
    if (msg.keys & (KEY_UP | KNOB_LEFT))
        *selected = (*selected == 0) ? last : (*selected - 1U);
    else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        *selected = (*selected >= last) ? 0 : (*selected + 1U);
    else if (msg.keys & KEY_1)
        navigate(ui_state);
    else if (msg.keys & KEY_ENTER)
        tune(ui_state, sync_rtx);
}

static int entryName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= list->count)
        return -1;

    snprintf(buf, max_len, "%s", list->entry[index].channel.name);
    return 0;
}

static int entryValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= list->count)
        return -1;

    _ui_waypointsDistance(buf, max_len, list->entry[index].metres);
    return 0;
}

void _ui_drawRepeaters(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), fixed ? "Nearest, fixed" : "Nearest");

    if (message != NULL)
        gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", message);
    else if (list != NULL)
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, entryName,
                              entryValue);
}

#endif // CONFIG_GPS && CONFIG_WAYPOINTS

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FIELD_TOOLS

#include "core/graphics.h"
#include "core/state.h"
#include "core/waypoints.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Fixed position, docs/specs/position.md.
 */

#define ENTRY_SIZE 12U   ///< "-179.123456" and its NUL.
#define DEGREE 1000000   ///< Microdegrees.
#define SHOWN_DIVIDER 10 ///< Microdegrees to the 5 decimals shown.

/**
 * Rows of the screen.
 */
enum fixedRow {
    FIXED_USE = 0,
    FIXED_LATITUDE,
    FIXED_LONGITUDE,
    FIXED_TAKE, ///< The position of the GPS becomes the fixed one.
    FIXED_ROWS, ///< Number of rows, not a row.
};

/**
 * The tool, on the heap while it is open.
 */
struct fixedTool {
    char entry[ENTRY_SIZE]; ///< Typed.
    const char *note;       ///< In place of the title until the next key.
    uint8_t selected;
    bool editing;           ///< The selected coordinate is being typed.
};

static struct fixedTool *fixed;

void _ui_fieldDegrees(char *buf, const size_t size, const int32_t microdegrees)
{
    const long value = labs((long)microdegrees);

    snprintf(buf, size, "%s%ld.%05ld", (microdegrees < 0) ? "-" : "",
             value / DEGREE, (value % DEGREE) / SHOWN_DIVIDER);
}

void _ui_fieldDrawFixed(void)
{
    struct position here;
    char lat[ENTRY_SIZE];
    char lon[ENTRY_SIZE];

    if (position_get(&here, &last_state.gps_data, &last_state.settings)
        != POSITION_FIXED)
        return;

    _ui_fieldDegrees(lat, sizeof(lat), here.latitude);
    _ui_fieldDegrees(lon, sizeof(lon), here.longitude);
    _ui_printFitted(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_WARNING), _ui_lineWidth(), "Fixed %s %s",
                    lat, lon);
}

static int enter(void)
{
    fixed = calloc(1, sizeof(*fixed));
    return (fixed == NULL) ? -ENOMEM : 0;
}

static void leave(void)
{
    free(fixed);
    fixed = NULL;
}

static void saveEntry(void)
{
    const bool isLatitude = fixed->selected == FIXED_LATITUDE;
    int32_t value;
    const int ret = isLatitude ? waypoints_parseLatitude(fixed->entry, &value) :
                                 waypoints_parseLongitude(fixed->entry, &value);

    if (ret < 0) {
        fixed->note = "Not a coordinate";
        return;
    }

    if (isLatitude)
        state.settings.gpsFixedLat = value;
    else
        state.settings.gpsFixedLon = value;
    state.settings.gpsFixed = true;
    fixed->editing = false;
}

static void editKey(const kbd_msg_t msg)
{
    const size_t length = strlen(fixed->entry);

    if (msg.keys & KEY_ENTER) {
        saveEntry();
    } else if (msg.keys & KEY_ESC) {
        if ((length == 0) || msg.long_press)
            fixed->editing = false;
        else
            fixed->entry[length - 1U] = '\0';
    } else if (msg.keys & KEY_HASH) {
        // The sign, at any time
        if (fixed->entry[0] == '-') {
            memmove(fixed->entry, fixed->entry + 1, length);
        } else if (length < (ENTRY_SIZE - 1U)) {
            memmove(fixed->entry + 1, fixed->entry, length + 1U);
            fixed->entry[0] = '-';
        }
    } else if (length < (ENTRY_SIZE - 1U)) {
        if ((msg.keys & KEY_STAR) && (strchr(fixed->entry, '.') == NULL))
            fixed->entry[length] = '.';
        else if (input_isNumberPressed(msg))
            fixed->entry[length] = (char)('0' + input_getPressedNumber(msg));
        else
            return;
        fixed->entry[length + 1U] = '\0';
    }
}

static void takeFromGps(void)
{
    const gps_t *gps = &state.gps_data;

    if (!gps_hasPosition(gps)) {
        fixed->note = "No GPS fix";
        return;
    }

    state.settings.gpsFixedLat = gps->latitude;
    state.settings.gpsFixedLon = gps->longitude;
    state.settings.gpsFixed = true;
    fixed->note = "Taken";
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys == 0)
        return true;

    fixed->note = NULL;
    if (fixed->editing) {
        editKey(msg);
        return true;
    }

    if (msg.keys & KEY_ESC)
        return false;

    fixed->selected = _ui_fieldMove(fixed->selected, FIXED_ROWS, msg);
    if ((msg.keys & KEY_ENTER) == 0)
        return true;

    switch (fixed->selected) {
        case FIXED_USE:
            state.settings.gpsFixed = !state.settings.gpsFixed;
            break;
        case FIXED_TAKE:
            takeFromGps();
            break;
        default:
            fixed->entry[0] = '\0';
            fixed->editing = true;
            break;
    }

    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    static const char *const names[FIXED_ROWS] = {
        "Without a fix",
        "Lat",
        "Lon",
        "Take from GPS",
    };
    const settings_t *settings = &last_state.settings;

    snprintf(left, size, "%s", names[index]);
    if (fixed->editing && (index == fixed->selected))
        snprintf(right, size, "%s_", fixed->entry);
    else if (index == FIXED_USE)
        snprintf(right, size, "%s", settings->gpsFixed ? "use" : "off");
    else if (index == FIXED_LATITUDE)
        _ui_fieldDegrees(right, size, settings->gpsFixedLat);
    else if (index == FIXED_LONGITUDE)
        _ui_fieldDegrees(right, size, settings->gpsFixedLon);
}

static void draw(void)
{
    const char *title = ui_fixedTool.name;

    if (fixed->note != NULL)
        title = fixed->note;
    else if (fixed->editing)
        title = "* point  # minus";
    _ui_fieldList(title, FIXED_ROWS, fixed->selected, row);
}

const struct fieldTool ui_fixedTool = {
    .name = "Fixed position",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_FIELD_TOOLS

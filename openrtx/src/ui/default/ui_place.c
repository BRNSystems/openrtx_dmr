/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FIELD_TOOLS

#include "core/graphics.h"
#include "core/locator.h"
#include "core/state.h"
#include "core/sun.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Locator, sun, docs/specs/position.md.
 */

#define SECONDS_PER_DAY 86400U
#define SECONDS_PER_ZONE 1800 ///< In a unit of the time zone.
#define SECONDS_PER_MINUTE 60U
#define MINUTES_PER_HOUR 60U

/**
 * Rows of the screen.
 */
enum placeRow {
    PLACE_LOCATOR = 0,
    PLACE_SOURCE, ///< Of the position.
    PLACE_RISE,
    PLACE_SET,
    PLACE_LENGTH, ///< Of the day.
    PLACE_DAWN,
    PLACE_DUSK,
    PLACE_NOON,
    PLACE_ROWS, ///< Number of rows, not a row.
};

/**
 * The tool, on the heap while it is open.
 */
struct place {
    struct sunDay sun;      ///< Rise and set.
    struct sunDay twilight; ///< Dawn and dusk.
    uint32_t updated;       ///< When they were calculated, 0 for never.
    struct position pos;    ///< Where.
    uint8_t selected;
};

static struct place *place;

/*
 * Middle of the local day a time is in.
 */
static uint32_t localNoon(const uint32_t time)
{
    const int32_t zone = state.settings.utc_timezone * SECONDS_PER_ZONE;
    const uint32_t local = time + (uint32_t)zone;

    return local - (local % SECONDS_PER_DAY) + (SECONDS_PER_DAY / 2U)
         - (uint32_t)zone;
}

static bool tick(void)
{
    const uint32_t now = _ui_fieldClock(&state.time);

    position_get(&place->pos, &state.gps_data, &state.settings);
    if ((now == 0) || (place->pos.source == POSITION_NONE)) {
        place->updated = 0;
        return false;
    }

    // Once a minute is plenty
    if ((place->updated != 0) && ((now - place->updated) < SECONDS_PER_MINUTE))
        return false;

    const uint32_t noon = localNoon(now);
    sun_day(noon, place->pos.latitude, place->pos.longitude, SUN_HORIZON,
            &place->sun);
    sun_day(noon, place->pos.latitude, place->pos.longitude, SUN_TWILIGHT,
            &place->twilight);
    place->updated = now;
    return true;
}

static int enter(void)
{
    place = calloc(1, sizeof(*place));
    if (place == NULL)
        return -ENOMEM;

    tick();
    return 0;
}

static void leave(void)
{
    free(place);
    place = NULL;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    place->selected = _ui_fieldMove(place->selected, PLACE_ROWS, msg);
    return true;
}

static void printTime(char *buf, const size_t size, const struct sunDay *day,
                      const uint32_t time)
{
    if (day->state == SUN_STAYS_UP)
        snprintf(buf, size, "up all day");
    else if (day->state == SUN_STAYS_DOWN)
        snprintf(buf, size, "none");
    else
        _ui_fieldTime(buf, size, time);
}

static void printLength(char *buf, const size_t size)
{
    uint32_t minutes = 0;

    if (place->sun.state == SUN_RISES)
        minutes = (place->sun.set - place->sun.rise) / SECONDS_PER_MINUTE;
    else if (place->sun.state == SUN_STAYS_UP)
        minutes = SECONDS_PER_DAY / SECONDS_PER_MINUTE;
    snprintf(buf, size, "%lu:%02lu h",
             (unsigned long)(minutes / MINUTES_PER_HOUR),
             (unsigned long)(minutes % MINUTES_PER_HOUR));
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    static const char *const names[PLACE_ROWS] = {
        "Locator", "Position", "Sunrise", "Sunset",
        "Day",     "Dawn",     "Dusk",    "Sun noon",
    };

    snprintf(left, size, "%s", names[index]);
    if (index == PLACE_LOCATOR) {
        char locator[LOCATOR_SIZE];
        locator_print(locator, place->pos.latitude, place->pos.longitude);
        snprintf(right, size, "%s", locator);
        return;
    }

    if (index == PLACE_SOURCE) {
        snprintf(right, size, "%s",
                 (place->pos.source == POSITION_FIXED) ? "fixed" : "GPS");
        return;
    }

    if (place->updated == 0) {
        snprintf(right, size, "no clock");
        return;
    }

    switch (index) {
        case PLACE_RISE:
            printTime(right, size, &place->sun, place->sun.rise);
            break;
        case PLACE_SET:
            printTime(right, size, &place->sun, place->sun.set);
            break;
        case PLACE_LENGTH:
            printLength(right, size);
            break;
        case PLACE_DAWN:
            printTime(right, size, &place->twilight, place->twilight.rise);
            break;
        case PLACE_DUSK:
            printTime(right, size, &place->twilight, place->twilight.set);
            break;
        default:
            _ui_fieldTime(right, size, place->sun.noon);
            break;
    }
}

static void draw(void)
{
    if (place->pos.source == POSITION_NONE)
        _ui_fieldMessage(ui_placeTool.name, "No position");
    else
        _ui_fieldList(ui_placeTool.name, PLACE_ROWS, place->selected, row);
}

const struct fieldTool ui_placeTool = {
    .name = "Locator, sun",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_FIELD_TOOLS

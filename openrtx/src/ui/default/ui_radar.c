/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_RADAR

#include "core/aprs_stations.h"
#include "core/graphics.h"
#include "core/radar.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Radar, docs/specs/radar.md: the APRS stations heard
 * around the own position.
 */

#define RADAR_X 48 ///< Centre of the view.
#define RADAR_Y 70
#define RADAR_RADIUS 44
#define TEXT_X 102
#define TEXT_Y 32
#define TEXT_LINE 13
#define TEXT_SIZE 16
#define TEXT_FONT FONT_SIZE_6PT
#define DOT_SIZE 3
#define MARK_SIZE 7
#define SPEED_MIN_KMH 3U ///< Slower than this the course means nothing.
#define METRES_PER_KM 1000U

/**
 * The tool, on the heap while it is open. A station is remembered by its
 * callsign, as its place in the list changes when others are heard.
 */
struct radar {
    char selected[APRS_STATION_CALL_SIZE]; ///< Empty for the nearest.
    uint8_t range;
};

static struct radar *radar;

/*
 * Index of the next station with a position from one on, going through the
 * list in a direction, or a negative value if there is none.
 */
static int nextStation(const int from, const int direction)
{
    const struct aprs_station_list *list = _ui_aprsStations();
    const int count = (int)list->count;

    for (int i = 1; i <= count; i++) {
        const int index = (from + (direction * i) + (2 * count)) % count;
        if (list->stations[index].hasPosition)
            return index;
    }

    return -ENOENT;
}

static uint32_t distanceTo(const struct position *here, const size_t index)
{
    const struct aprs_station *station = &_ui_aprsStations()->stations[index];

    return gps_distance(here->latitude, here->longitude, station->latitude,
                        station->longitude);
}

/*
 * Index of the station selected, else of the nearest one.
 */
static int selectedStation(const struct position *here)
{
    const struct aprs_station_list *list = _ui_aprsStations();
    int nearest = -ENOENT;

    for (int i = 0; i < (int)list->count; i++) {
        const struct aprs_station *station = &list->stations[i];
        if (!station->hasPosition)
            continue;
        if (strcmp(station->callsign, radar->selected) == 0)
            return i;
        if ((nearest < 0)
            || (distanceTo(here, (size_t)i)
                < distanceTo(here, (size_t)nearest)))
            nearest = i;
    }

    return nearest;
}

static int enter(void)
{
    struct position here;

    radar = calloc(1, sizeof(*radar));
    if (radar == NULL)
        return -ENOMEM;

    // Far enough for all of them
    uint32_t farthest = 0;
    if (position_get(&here, &state.gps_data, &state.settings)
        != POSITION_NONE) {
        const struct aprs_station_list *list = _ui_aprsStations();
        for (size_t i = 0; i < list->count; i++) {
            if (!list->stations[i].hasPosition)
                continue;
            const uint32_t distance = distanceTo(&here, i);
            if (distance > farthest)
                farthest = distance;
        }
    }
    radar->range = (uint8_t)radar_rangeFor(farthest);
    return 0;
}

static void leave(void)
{
    free(radar);
    radar = NULL;
}

static void selectNext(const int direction)
{
    struct position here;

    position_get(&here, &state.gps_data, &state.settings);
    const int now = selectedStation(&here);
    if (now < 0)
        return;

    const int next = nextStation(now, direction);
    strcpy(radar->selected, _ui_aprsStations()->stations[next].callsign);
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if ((msg.keys & KEY_UP) && (radar->range > 0))
        radar->range--;
    else if ((msg.keys & KEY_DOWN) && (radar->range < (RADAR_RANGES - 1U)))
        radar->range++;
    else if (msg.keys & (KEY_LEFT | KNOB_LEFT))
        selectNext(-1);
    else if (msg.keys & (KEY_RIGHT | KNOB_RIGHT))
        selectNext(1);
    else if (msg.keys & KEY_ENTER)
        state.settings.radarCourseUp = !state.settings.radarCourseUp;

    return true;
}

static void drawText(const uint8_t line, const color_t color, const char *text)
{
    const point_t pos = { TEXT_X, (int16_t)(TEXT_Y + (line * TEXT_LINE)) };

    gfx_print(pos, TEXT_FONT, TEXT_ALIGN_LEFT, color, "%s", text);
}

static void printDistance(char *buf, const size_t size, const uint32_t metres)
{
    if (metres < METRES_PER_KM)
        snprintf(buf, size, "%lu m", (unsigned long)metres);
    else if (metres < (10U * METRES_PER_KM))
        snprintf(buf, size, "%lu.%lu km",
                 (unsigned long)(metres / METRES_PER_KM),
                 (unsigned long)((metres % METRES_PER_KM) / 100U));
    else
        snprintf(buf, size, "%lu km", (unsigned long)(metres / METRES_PER_KM));
}

static void drawSquare(const point_t centre, const uint16_t size,
                       const color_t color, const bool fill)
{
    const point_t corner = {
        (int16_t)(centre.x - (size / 2)),
        (int16_t)(centre.y - (size / 2)),
    };

    gfx_drawRect(corner, size, size, color, fill);
}

static void drawRings(const uint16_t up)
{
    const color_t dim = theme_color(THEME_DIM);
    const point_t centre = { RADAR_X, RADAR_Y };
    int16_t x;
    int16_t y;

    gfx_drawCircle(centre, RADAR_RADIUS, dim);
    gfx_drawCircle(centre, RADAR_RADIUS / 2, dim);
    drawSquare(centre, DOT_SIZE, theme_color(THEME_ACCENT), true);

    // North, wherever it is
    radar_place(1, 0, up, 1, RADAR_RADIUS - 6, &x, &y);
    const point_t north = { (int16_t)(RADAR_X + x - 3),
                            (int16_t)(RADAR_Y + y + 4) };
    gfx_print(north, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "N");
}

static void drawStations(const struct position *here, const uint16_t up,
                         const int selected)
{
    const struct aprs_station_list *list = _ui_aprsStations();

    for (size_t i = 0; i < list->count; i++) {
        const struct aprs_station *station = &list->stations[i];
        int16_t x;
        int16_t y;

        if (!station->hasPosition)
            continue;

        const bool inside =
            radar_place(distanceTo(here, i),
                        gps_bearing(here->latitude, here->longitude,
                                    station->latitude, station->longitude),
                        up, radar_range(radar->range), RADAR_RADIUS, &x, &y);
        const point_t pos = { (int16_t)(RADAR_X + x), (int16_t)(RADAR_Y + y) };

        // Those out of range are open squares on the edge
        drawSquare(pos, DOT_SIZE, theme_color(THEME_TEXT), inside);
        if ((int)i == selected)
            drawSquare(pos, MARK_SIZE, theme_color(THEME_ACCENT), false);
    }
}

static void drawSelected(const struct position *here, const int selected)
{
    const color_t color = theme_color(THEME_TEXT);
    char text[TEXT_SIZE];

    if (selected < 0) {
        _ui_fieldTitle("None heard yet");
        return;
    }

    const struct aprs_station *station =
        &_ui_aprsStations()->stations[selected];
    _ui_fieldTitle(station->callsign);
    printDistance(text, sizeof(text), distanceTo(here, (size_t)selected));
    drawText(3, color, text);
    snprintf(text, sizeof(text), "%03u deg",
             gps_bearing(here->latitude, here->longitude, station->latitude,
                         station->longitude));
    drawText(4, color, text);
    if (here->source == POSITION_FIXED)
        drawText(6, theme_color(THEME_WARNING), "Fixed");
}

static void draw(void)
{
    const gps_t *gps = &last_state.gps_data;
    struct position here;
    char text[TEXT_SIZE];

    if (position_get(&here, gps, &last_state.settings) == POSITION_NONE) {
        _ui_fieldMessage("Radar", "No position");
        return;
    }

    const bool courseUp = last_state.settings.radarCourseUp
                       && gps_hasPosition(gps) && (gps->speed >= SPEED_MIN_KMH)
                       && (gps->tmg_true >= 0);
    const uint16_t up = courseUp ? (uint16_t)gps->tmg_true : 0;
    const int selected = selectedStation(&here);

    drawRings(up);
    drawStations(&here, up, selected);

    printDistance(text, sizeof(text), radar_range(radar->range));
    drawText(0, theme_color(THEME_TEXT), text);
    if (courseUp)
        snprintf(text, sizeof(text), "%03u up", up);
    else
        snprintf(text, sizeof(text), "%s",
                 last_state.settings.radarCourseUp ? "Standing" : "North up");
    drawText(1, theme_color(THEME_DIM), text);
    drawSelected(&here, selected);
}

const struct fieldTool ui_radarTool = {
    .name = "Radar",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_RADAR

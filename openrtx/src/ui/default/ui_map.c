/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_MAP

#include "core/gps.h"
#include "core/graphics.h"
#include "core/map.h"
#include "core/position.h"
#include "core/state.h"
#include "core/waypoints.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Map, docs/specs/map.md.
 */

#define MAP_TOP (CONFIG_SCREEN_HEIGHT - MAP_HEIGHT)
#define SCALE_START 3U ///< 20 m a pixel.
#define SCALE_BAR 50   ///< Pixels.
#define TEXT_BOTTOM (CONFIG_SCREEN_HEIGHT - 3)
#define TEXT_FONT FONT_SIZE_5PT
#define MOVE_X ((int16_t)(MAP_WIDTH / 3U))
#define MOVE_Y ((int16_t)(MAP_HEIGHT / 3U))
#define FOLLOW_MARGIN 30 ///< Pixels from the edge that move the view.
#define DOT_SIZE 3
#define MARK_SIZE 7
#define METRES_PER_KM 1000U
#define TITLE_SIZE 40
#define OWN (-1) ///< The own position as a point.

static const color_t minorColor = { 110, 110, 110, 255 };
static const color_t waterColor = { 40, 110, 255, 255 };

/**
 * The tool, on the heap while it is open.
 */
struct mapPage {
    struct mapPicture picture;
    struct waypoints waypoints;
    struct mapView view;
    int16_t selected; ///< Point, OWN for none.
    int8_t error;     ///< Of map_draw(), 0 for a map.
    bool follow;      ///< The own position stays on the screen.
    bool stale;       ///< The view has changed.
};

/**
 * Something on the map.
 */
struct mapPoint {
    int32_t latitude;
    int32_t longitude;
    const char *name;
    bool isStation;
};

static struct mapPage *page;

static bool ownPosition(struct position *here)
{
    return position_get(here, &state.gps_data, &state.settings)
        != POSITION_NONE;
}

static int stationCount(void)
{
#ifdef CONFIG_APRS
    return (int)_ui_aprsStations()->count;
#else
    return 0;
#endif
}

/*
 * A point by its number, the stations first. False for a station without a
 * position.
 */
static bool getPoint(const int index, struct mapPoint *point)
{
    const int stations = stationCount();

#ifdef CONFIG_APRS
    if (index < stations) {
        const struct aprs_station *s = &_ui_aprsStations()->stations[index];
        point->latitude = s->latitude;
        point->longitude = s->longitude;
        point->name = s->callsign;
        point->isStation = true;
        return s->hasPosition;
    }
#endif

    const struct waypoint *w = &page->waypoints.point[index - stations];
    point->latitude = w->latitude;
    point->longitude = w->longitude;
    point->name = w->name;
    point->isStation = false;
    return true;
}

static int pointCount(void)
{
    return stationCount() + (int)page->waypoints.count;
}

static void showPlace(const int32_t latitude, const int32_t longitude)
{
    page->view.latitude = latitude;
    page->view.longitude = longitude;
    page->stale = true;
}

static int enter(void)
{
    struct position here;
    struct mapPoint point;

    page = calloc(1, sizeof(*page));
    if (page == NULL)
        return -ENOMEM;

    // Without waypoints the list is empty
    (void)waypoints_load(&page->waypoints);
    page->view.scale = SCALE_START;
    page->selected = OWN;
    page->follow = true;
    if (ownPosition(&here))
        showPlace(here.latitude, here.longitude);
    else if ((pointCount() > 0) && getPoint(pointCount() - 1, &point))
        showPlace(point.latitude, point.longitude);
    page->stale = true;
    return 0;
}

static void leave(void)
{
    waypoints_free(&page->waypoints);
    free(page);
    page = NULL;
}

/*
 * Keep the own position on the screen.
 */
static void followPosition(void)
{
    struct position here;
    int16_t x;
    int16_t y;

    if (!page->follow || !ownPosition(&here))
        return;

    map_place(&page->view, here.latitude, here.longitude, &x, &y);
    if ((x < FOLLOW_MARGIN) || (x >= ((int16_t)MAP_WIDTH - FOLLOW_MARGIN))
        || (y < FOLLOW_MARGIN) || (y >= ((int16_t)MAP_HEIGHT - FOLLOW_MARGIN)))
        showPlace(here.latitude, here.longitude);
}

static void selectNext(const int direction)
{
    const int count = pointCount() + 1; // And the own position
    int index = page->selected + 1;
    struct mapPoint point;

    do {
        index = (index + direction + count) % count;
    } while ((index != 0) && !getPoint(index - 1, &point));
    page->selected = (int16_t)(index - 1);
}

static void goToSelected(void)
{
    struct mapPoint point;

    page->follow = (page->selected == OWN);
    if (!page->follow && (page->selected < pointCount())
        && getPoint(page->selected, &point))
        showPlace(point.latitude, point.longitude);
}

static void move(const int16_t x, const int16_t y)
{
    map_move(&page->view, x, y);
    page->follow = false;
    page->stale = true;
}

static void zoom(const int step)
{
    const int scale = page->view.scale + step;

    if ((scale < 0) || (scale >= (int)MAP_SCALES))
        return;
    page->view.scale = (uint8_t)scale;
    page->stale = true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & KEY_UP)
        zoom(-1);
    else if (msg.keys & KEY_DOWN)
        zoom(1);
    else if (msg.keys & (KEY_LEFT | KNOB_LEFT))
        selectNext(-1);
    else if (msg.keys & (KEY_RIGHT | KNOB_RIGHT))
        selectNext(1);
    else if (msg.keys & KEY_2)
        move(0, -MOVE_Y);
    else if (msg.keys & KEY_8)
        move(0, MOVE_Y);
    else if (msg.keys & KEY_4)
        move(-MOVE_X, 0);
    else if (msg.keys & KEY_6)
        move(MOVE_X, 0);
    else if (msg.keys & KEY_ENTER)
        goToSelected();
    else if (msg.keys & KEY_0)
        page->follow = true;

    return true;
}

static void drawPicture(void)
{
    // A theme without blue, for the night, or without greys keeps its colours
    const color_t text = theme_color(THEME_TEXT);
    const bool plain = (text.b == 0) || (text.g == theme_color(THEME_DIM).g);
    const struct mapPicture *picture = &page->picture;
    const color_t colors[] = {
        [MAP_EMPTY] = theme_color(THEME_BACKGROUND),
        [MAP_MINOR] = plain ? theme_color(THEME_DIM) : minorColor,
        [MAP_MAIN] = theme_color(THEME_TEXT),
        [MAP_WATER] = plain ? theme_color(THEME_BAR) : waterColor,
    };

    for (size_t y = 0; y < MAP_HEIGHT; y++) {
        for (size_t x = 0; x < MAP_WIDTH; x++) {
            const uint8_t kind = map_pixel(picture, x, y);
            const point_t pos = { (int16_t)x, (int16_t)(MAP_TOP + y) };
            if (kind != MAP_EMPTY)
                gfx_setPixel(pos, colors[kind]);
        }
    }

    for (size_t i = 0; i < picture->nameCount; i++) {
        const struct mapName *name = &picture->names[i];
        const point_t pos = { name->x, (int16_t)(MAP_TOP + name->y) };
        gfx_print(pos, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT),
                  "%s", name->text);
    }
}

static void drawSquare(const int16_t x, const int16_t y, const uint16_t size,
                       const color_t color, const bool fill)
{
    const point_t corner = { (int16_t)(x - (size / 2)),
                             (int16_t)(MAP_TOP + y - (size / 2)) };

    gfx_drawRect(corner, size, size, color, fill);
}

static void drawPoints(const struct position *here, const bool known)
{
    const color_t mark = theme_color(THEME_WARNING);
    const color_t accent = theme_color(THEME_ACCENT);
    struct mapPoint point;
    int16_t x;
    int16_t y;

    for (int i = 0; i < pointCount(); i++) {
        if (!getPoint(i, &point)
            || !map_place(&page->view, point.latitude, point.longitude, &x, &y))
            continue;
        drawSquare(x, y, DOT_SIZE + 2, mark, point.isStation);
        if (i == page->selected)
            drawSquare(x, y, MARK_SIZE + 2, accent, false);
    }

    if (known
        && map_place(&page->view, here->latitude, here->longitude, &x, &y))
        drawSquare(x, y, MARK_SIZE, accent, true);
}

/*
 * The point selected with distance and bearing, or what the map is.
 */
static void drawTitle(const struct position *here, const bool known)
{
    struct mapPoint point;
    char text[TITLE_SIZE];

    if ((page->selected == OWN) || (page->selected >= pointCount())
        || !getPoint(page->selected, &point)) {
        _ui_fieldTitle((page->error == -ENOENT) ? "No map file" :
                       (page->error < 0)        ? "Map unreadable" :
                       known                    ? "Map" :
                                                  "No position");
        return;
    }
    if (!known) {
        _ui_fieldTitle(point.name);
        return;
    }

    const uint32_t metres = gps_distance(here->latitude, here->longitude,
                                         point.latitude, point.longitude);
    const bool far = (metres >= (10U * METRES_PER_KM));
    snprintf(text, sizeof(text), "%s %lu%s %03u", point.name,
             (unsigned long)(far ? (metres / METRES_PER_KM) : metres),
             far ? "km" : "m",
             gps_bearing(here->latitude, here->longitude, point.latitude,
                         point.longitude));
    _ui_fieldTitle(text);
}

static void drawScale(void)
{
    const color_t color = theme_color(THEME_ACCENT);
    const uint32_t metres = (uint32_t)map_metres(page->view.scale) * SCALE_BAR;
    const point_t from = { 2, CONFIG_SCREEN_HEIGHT - 2 };
    const point_t to = { 2 + SCALE_BAR, CONFIG_SCREEN_HEIGHT - 2 };
    const point_t text = { 2, TEXT_BOTTOM - 1 };

    gfx_drawLine(from, to, color);
    if (metres < METRES_PER_KM)
        gfx_print(text, TEXT_FONT, TEXT_ALIGN_LEFT, color, "%lu m",
                  (unsigned long)metres);
    else
        gfx_print(text, TEXT_FONT, TEXT_ALIGN_LEFT, color, "%lu.%lu km",
                  (unsigned long)(metres / METRES_PER_KM),
                  (unsigned long)((metres % METRES_PER_KM) / 100U));
    if (page->error == 0)
        gfx_print(text, TEXT_FONT, TEXT_ALIGN_RIGHT, theme_color(THEME_DIM),
                  "(c) OpenStreetMap");
}

static void draw(void)
{
    struct position here;
    const bool known = ownPosition(&here);

    followPosition();
    if (page->stale) {
        page->error = (int8_t)map_draw(&page->view, &page->picture);
        page->stale = false;
    }

    drawPicture();
    drawPoints(&here, known);
    drawScale();
    drawTitle(&here, known);
}

const struct fieldTool ui_mapTool = {
    .name = "Map",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_MAP

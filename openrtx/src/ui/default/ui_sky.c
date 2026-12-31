/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#if defined(CONFIG_GPS) && defined(CONFIG_GPS_SKY)

#include "core/graphics.h"
#include "core/radar.h"
#include "core/state.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include <stdio.h>

/*
 * GPS screen, key 5: the satellites in view, docs/specs/comfort.md.
 */

#define SKY_X 48 ///< Centre of the sky.
#define SKY_Y 66
#define SKY_RADIUS 44
#define TEXT_X 102
#define TEXT_Y 36
#define TEXT_LINE 13
#define TEXT_SIZE 16
#define TEXT_FONT FONT_SIZE_6PT
#define ZENITH 90U ///< Degrees over the horizon.
#define DOT_SIZE 5
#define BAR_WIDTH 9
#define BAR_PITCH 13
#define BAR_LEFT 4
#define BAR_BOTTOM 100
#define BAR_HEIGHT 70
#define SNR_TOP 50U    ///< Signal of a full bar, dB-Hz.
#define SNR_GOOD 35U   ///< Enough for a good fix.
#define SNR_USABLE 20U ///< Below it a satellite is hardly used.
#define SAT_COUNT ARRAY_SIZE(((gps_t *)0)->satellites)

static bool bars; ///< The signals are shown, not the sky.

void _ui_skyEnter(void)
{
    state.ui_screen = GPS_SKY;
}

void _ui_skyKey(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ESC)
        state.ui_screen = MENU_GPS;
    else if (msg.keys & (KEY_ENTER | KEY_LEFT | KEY_RIGHT))
        bars = !bars;
}

static bool isUsed(const gps_t *gps, const uint8_t id)
{
    return (id > 0) && (id <= 32) && ((gps->active_sats >> (id - 1U)) & 1U);
}

static color_t signalColor(const uint8_t snr)
{
    if (snr >= SNR_GOOD)
        return theme_color(THEME_GOOD);
    if (snr >= SNR_USABLE)
        return theme_color(THEME_ACCENT);
    if (snr > 0)
        return theme_color(THEME_WARNING);

    return theme_color(THEME_DIM);
}

static void drawText(const uint8_t line, const color_t color, const char *text)
{
    const point_t pos = { TEXT_X, (int16_t)(TEXT_Y + (line * TEXT_LINE)) };

    gfx_print(pos, TEXT_FONT, TEXT_ALIGN_LEFT, color, "%s", text);
}

static void drawSatellite(const gps_t *gps, const gpssat_t *sat)
{
    const uint32_t low = (sat->elevation < ZENITH) ? (ZENITH - sat->elevation) :
                                                     0;
    int16_t x;
    int16_t y;

    radar_place(low, sat->azimuth, 0, ZENITH, SKY_RADIUS, &x, &y);
    const point_t corner = { (int16_t)(SKY_X + x - (DOT_SIZE / 2)),
                             (int16_t)(SKY_Y + y - (DOT_SIZE / 2)) };
    const point_t label = { (int16_t)(corner.x + DOT_SIZE + 1),
                            (int16_t)(corner.y + DOT_SIZE) };
    const color_t color = signalColor(sat->snr);

    gfx_drawRect(corner, DOT_SIZE, DOT_SIZE, color, isUsed(gps, sat->id));
    gfx_print(label, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "%u",
              sat->id);
}

static void drawSky(const gps_t *gps)
{
    static const point_t centre = { SKY_X, SKY_Y };
    static const point_t north = { SKY_X - 3, SKY_Y - SKY_RADIUS + 8 };
    const color_t dim = theme_color(THEME_DIM);
    char text[TEXT_SIZE];
    uint8_t used = 0;
    uint8_t best = 0;

    gfx_drawCircle(centre, SKY_RADIUS, dim);
    gfx_drawCircle(centre, SKY_RADIUS / 2, dim);
    gfx_print(north, TEXT_FONT, TEXT_ALIGN_LEFT, dim, "N");

    for (size_t i = 0; i < SAT_COUNT; i++) {
        const gpssat_t *sat = &gps->satellites[i];
        if (sat->id == 0)
            continue;
        drawSatellite(gps, sat);
        if (isUsed(gps, sat->id))
            used++;
        if (sat->snr > best)
            best = sat->snr;
    }

    sniprintf(text, sizeof(text), "%u in view", gps->satellites_in_view);
    drawText(0, theme_color(THEME_TEXT), text);
    sniprintf(text, sizeof(text), "%u used", used);
    drawText(1, theme_color(THEME_TEXT), text);
    sniprintf(text, sizeof(text), "%u dB-Hz", best);
    drawText(3, signalColor(best), text);
    sniprintf(text, sizeof(text), "HDOP %u.%u", gps->hdop / 100U,
              (gps->hdop % 100U) / 10U);
    drawText(4, theme_color(THEME_TEXT), text);
}

/*
 * A number in the middle of a bar at x.
 */
static void drawBarText(const int16_t x, const int16_t y, const color_t color,
                        const uint8_t number)
{
    const int16_t digit = 5; // Width in the smallest font
    const int16_t digits = (number > 99) ? 3 : ((number > 9) ? 2 : 1);
    const point_t pos = { (int16_t)(x + ((BAR_WIDTH - (digits * digit)) / 2)),
                          y };

    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, color, "%u", number);
}

static void drawBars(const gps_t *gps)
{
    static const point_t left = { BAR_LEFT, BAR_BOTTOM + 1 };

    gfx_drawHLine(left.y, 1, theme_color(THEME_DIM));
    for (size_t i = 0; i < SAT_COUNT; i++) {
        const gpssat_t *sat = &gps->satellites[i];
        if (sat->id == 0)
            continue;

        const uint8_t snr = (sat->snr < SNR_TOP) ? sat->snr : SNR_TOP;
        const uint16_t height = (uint16_t)(((snr * BAR_HEIGHT) / SNR_TOP) + 1U);
        const int16_t x = (int16_t)(BAR_LEFT + (i * BAR_PITCH));
        const point_t corner = { x, (int16_t)(BAR_BOTTOM - height) };
        drawBarText(x, (int16_t)(corner.y - 2), theme_color(THEME_DIM),
                    sat->snr);
        drawBarText(x, BAR_BOTTOM + 9, theme_color(THEME_TEXT), sat->id);
        gfx_drawRect(corner, BAR_WIDTH, height, signalColor(sat->snr),
                     isUsed(gps, sat->id));
    }
}

void _ui_drawSky(void)
{
    const gps_t *gps = &last_state.gps_data;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), bars ? "Signals" : "Satellites");

    if (!last_state.settings.gps_enabled) {
        gfx_print(layout.line2_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "GPS OFF");
        return;
    }

    if (bars)
        drawBars(gps);
    else
        drawSky(gps);
    gfx_print(layout.bottom_pos, TEXT_FONT, TEXT_ALIGN_CENTER,
              theme_color(THEME_DIM), "Full: used   Enter: %s",
              bars ? "sky" : "signals");
}

#endif // CONFIG_GPS && CONFIG_GPS_SKY

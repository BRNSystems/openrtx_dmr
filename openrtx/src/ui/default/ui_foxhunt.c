/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_FOX_HUNT

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/fox_history.h"
#include "core/foxhunt.h"
#include "core/rssi.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#define BEEP_TICKS 3     ///< Beep length in vp_tick() calls, 75 ms.
#define METER_FLOOR -127 ///< Level at the left end of the meter, dBm.
#define EAR_TICKS 4      ///< Tone length in vp_tick() calls, 100 ms.
#define METER_H 8        ///< Meter height, pixels.
#define METRES_PER_KM 1000U
#define TEXT_SIZE 32     ///< Longest line of text, terminated.

#ifdef CONFIG_BEEP_VOLUME
static uint8_t beepPercent = FOXHUNT_VOLUME_FOLLOW; ///< Beep volume set.
#endif

#ifdef CONFIG_FOX_HISTORY
#define LABEL_HEIGHT 8 ///< Of a level beside the graph.
#define GRAPH_X 28     ///< Of the history, FOX_HISTORY_COLUMNS wide.
#define GRAPH_Y 32
#define GRAPH_HEIGHT 72

static struct foxHistory *history; ///< On the heap while a hunt is on.
static bool historyShown;
#endif

#ifdef CONFIG_FOX_EAR
static struct foxhuntEar ear;
#endif

static rssi_t squelchDbm(const settings_t *settings)
{
#ifdef CONFIG_RSSI_CAL
    return settings->sqlDbm;
#else
    return rssi_sqlFromLevel(settings->sqlLevel);
#endif
}

static const gps_t *gpsPosition(void)
{
#ifdef CONFIG_GPS
    if (state.gpsDetected && state.settings.gps_enabled)
        return &state.gps_data;
#endif
    return NULL;
}

/*
 * Give the beeps the volume of the setting, or the speaker's.
 */
static void setBeepVolume(const uint8_t index)
{
#ifdef CONFIG_BEEP_VOLUME
    const uint8_t percent = foxhunt_volume(index);

    if (percent == beepPercent)
        return;

    platform_setBeepVolume((uint8_t)((percent * UINT8_MAX) / 100));
    beepPercent = percent;
#else
    (void)index;
#endif
}

void _ui_foxhuntEnter(void)
{
    foxhunt_reset(&state.fox);
#ifdef CONFIG_FOX_EAR
    memset(&ear, 0, sizeof(ear));
#endif
    state.foxActive = true;
#ifdef CONFIG_FOX_HISTORY
    // Without the memory the hunt goes on, only the history stays empty
    if (history == NULL)
        history = calloc(1, sizeof(*history));
    historyShown = false;
#endif
    setBeepVolume(state.settings.foxVolume);
}

void _ui_foxhuntExit(void)
{
    state.foxActive = false;
#ifdef CONFIG_FOX_HISTORY
    free(history);
    history = NULL;
#endif
    setBeepVolume(FOXHUNT_VOLUME_DEFAULT);
}

void _ui_foxhuntHost(ui_state_t *ui_state, const uint8_t request)
{
    if ((request == HOST_REQUEST_FOX_START) && !state.foxActive) {
        if ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            ui_state->last_main_state = state.ui_screen;
        _ui_foxhuntEnter();
        state.ui_screen = FOX_HUNT;
    } else if ((request == HOST_REQUEST_FOX_STOP) && state.foxActive) {
        _ui_foxhuntExit();
        state.ui_screen = ui_state->last_main_state;
    }
}

void _ui_foxhuntKey(const kbd_msg_t msg)
{
    const uint8_t ranges = foxhunt_pitchRangeCount();
    const uint8_t range = state.settings.foxPitch;

    if (msg.keys & (KEY_ENTER | KEY_0)) {
        foxhunt_reset(&state.fox);
#ifdef CONFIG_FOX_EAR
        memset(&ear, 0, sizeof(ear));
    } else if (msg.keys & KEY_2) {
        state.settings.foxEar = !state.settings.foxEar;
#endif
    } else if (msg.keys & KEY_HASH) {
        state.settings.foxBeep = !state.settings.foxBeep;
    } else if (msg.keys & KEY_1) {
        if (range > 0)
            state.settings.foxPitch = range - 1;
    } else if (msg.keys & KEY_3) {
        if (range + 1 < ranges)
            state.settings.foxPitch = range + 1;
#ifdef CONFIG_FOX_HISTORY
    } else if (msg.keys & KEY_STAR) {
        historyShown = !historyShown;
#endif
    }
}

/*
 * Pitch and length of the next tone, 0 Hz for none now.
 */
static uint16_t nextTone(const rssi_t level, uint16_t *ticks)
{
    struct foxhunt *fox = &state.fox;
    const settings_t *s = &state.settings;

#ifdef CONFIG_FOX_EAR
    if (s->foxEar) {
        foxhunt_earAdd(&ear, level);
        *ticks = EAR_TICKS;
        return foxhunt_beepDue(fox, getTick(), FOXHUNT_EAR_MS) ?
                   foxhunt_earPitch(&ear, squelchDbm(s), s->foxPitch) :
                   0;
    }
#endif

    *ticks = BEEP_TICKS;
    if (!foxhunt_beepDue(fox, getTick(), foxhunt_periodMs(s->foxPeriod)))
        return 0;

    return foxhunt_pitch(level, squelchDbm(s), foxhunt_topDbm(s->foxTop),
                         s->foxPitch);
}

void _ui_foxhuntStatus(void)
{
    struct foxhunt *fox = &state.fox;
    const rssi_t level = rtx_getRssi();

    // No level to measure, and no beeps into the microphone
    if (rtx_isTransmitting())
        return;

    foxhunt_update(fox, level, gpsPosition());
#ifdef CONFIG_FOX_HISTORY
    if (history != NULL)
        foxHistory_add(history, level, state.settings.foxHistory,
                       (uint32_t)getTick());
#endif

    // The setting may change from the host link while the screen is open
    setBeepVolume(state.settings.foxVolume);

    if (!state.settings.foxBeep)
        return;

    // A tone would cut a voice prompt short: skip this one
    uint16_t ticks;
    const uint16_t pitch = nextTone(level, &ticks);
    if ((pitch != 0) && !vp_isPlaying())
        vp_tone(pitch, ticks);
}

static void printLevel(const point_t pos, const char *label, const rssi_t level,
                       const color_t color)
{
    char sunit[RSSI_SUNIT_NAME_SIZE];

    rssi_sUnitName(rssi_sMeterLevel(level, last_state.settings.sMeterScale),
                   sunit);
    gfx_print(pos, layout.line1_font, TEXT_ALIGN_CENTER, color, "%s %lddBm %s",
              label, (long)level, sunit);
}

/*
 * Horizontal position of a level on the meter.
 */
static int16_t meterX(const rssi_t level, const uint16_t width)
{
    rssi_t above = level - METER_FLOOR;
    const rssi_t span = foxhunt_topDbm(last_state.settings.foxTop)
                      - METER_FLOOR;

    if (above < 0)
        above = 0;
    if (above > span)
        above = span;

    return (int16_t)((above * width) / span);
}

static void drawMeter(const struct foxhunt *fox, const rssi_t level,
                      const int16_t y)
{
    const uint16_t width = _ui_lineWidth();
    const int16_t x0 = (int16_t)layout.horizontal_pad;
    const point_t frame = { x0, y };

    gfx_drawRect(frame, width, METER_H, theme_color(THEME_DIM), false);

    const int16_t fill = meterX(level, width);
    if (fill > 0)
        gfx_drawRect(frame, (uint16_t)fill, METER_H, theme_color(THEME_BAR),
                     true);

    if (fox->hasMax) {
        const int16_t x = x0 + meterX(fox->max, width);
        const point_t top = { x, y };
        const point_t bottom = { x, (int16_t)(y + METER_H - 1) };
        gfx_drawLine(top, bottom, theme_color(THEME_ACCENT));
    }
}

#ifdef CONFIG_GPS
static void printMaxPosition(const struct foxhunt *fox, const point_t pos)
{
    const gps_t *gps = &last_state.gps_data;
    char text[TEXT_SIZE];

    if (!fox->hasMax) {
        text[0] = '\0';
    } else if (!fox->hasMaxPos) {
        snprintf(text, sizeof(text), "Max: no GPS fix");
    } else if (!gps_hasPosition(gps)) {
        snprintf(text, sizeof(text), "No GPS fix now");
    } else {
        const uint32_t m = gps_distance(gps->latitude, gps->longitude,
                                        fox->maxLat, fox->maxLon);
        const uint16_t deg = gps_bearing(gps->latitude, gps->longitude,
                                         fox->maxLat, fox->maxLon);
        if (m < METRES_PER_KM)
            snprintf(text, sizeof(text), "Max %lum %udeg", (unsigned long)m,
                     deg);
        else
            snprintf(text, sizeof(text), "Max %lu.%lukm %udeg",
                     (unsigned long)(m / METRES_PER_KM),
                     (unsigned long)((m % METRES_PER_KM) / 100), deg);
    }

    gfx_print(pos, layout.line4_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), text);
}
#endif

#ifdef CONFIG_FOX_HISTORY
/*
 * Height of a level over the floor of the graph.
 */
static int16_t graphHeight(const rssi_t level)
{
    return meterX(level, GRAPH_HEIGHT);
}

static void drawColumns(void)
{
    const color_t color = theme_color(THEME_BAR);

    for (int16_t i = 0; i < FOX_HISTORY_COLUMNS; i++) {
        const int8_t level = foxHistory_column(history, (size_t)i);
        const int16_t height = (level == FOX_HISTORY_NOTHING) ?
                                   0 :
                                   graphHeight(level);
        const point_t top = { (int16_t)(GRAPH_X + FOX_HISTORY_COLUMNS - 1 - i),
                              (int16_t)(GRAPH_Y + GRAPH_HEIGHT - height) };
        if (height > 0)
            gfx_drawRect(top, 1, (uint16_t)height, color, true);
    }
}

/*
 * A level as a line over the graph, with its dBm on the left.
 */
static void drawLevel(const rssi_t level, const color_t color)
{
    const int16_t y = (int16_t)(GRAPH_Y + GRAPH_HEIGHT - graphHeight(level));
    const point_t left = { GRAPH_X, y };
    const point_t right = { GRAPH_X + FOX_HISTORY_COLUMNS - 1, y };
    const point_t label = { 1, (int16_t)(y + 3) };

    gfx_drawLine(left, right, color);
    gfx_print(label, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color, "%ld", (long)level);
}

static void drawHistory(const struct foxhunt *fox, const rssi_t level)
{
    static const point_t corner = { GRAPH_X - 1, GRAPH_Y - 1 };
    const unsigned minutes = foxHistory_minutes(last_state.settings.foxHistory);
    const rssi_t squelch = squelchDbm(&last_state.settings);

    gfx_drawRect(corner, FOX_HISTORY_COLUMNS + 2, GRAPH_HEIGHT + 2,
                 theme_color(THEME_DIM), false);
    if (history != NULL)
        drawColumns();
    if (fox->hasMax)
        drawLevel(fox->max, theme_color(THEME_ACCENT));
    // Its label would be on the one of the highest level
    if (!fox->hasMax
        || (abs(graphHeight(squelch) - graphHeight(fox->max)) >= LABEL_HEIGHT))
        drawLevel(squelch, theme_color(THEME_DIM));
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%ld dBm  %u min", (long)level, minutes);
}
#endif

void _ui_drawFoxhunt(void)
{
    const struct foxhunt *fox = &last_state.fox;
    const rssi_t level = rtx_getRssi();
    uint16_t low;
    uint16_t high;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Fox hunt");

#ifdef CONFIG_FOX_HISTORY
    if (historyShown) {
        drawHistory(fox, level);
        return;
    }
#endif

    printLevel(layout.line1_pos, "Now", level, theme_color(THEME_TEXT));
    if (fox->hasMax)
        printLevel(layout.line2_pos, "Max", fox->max,
                   theme_color(THEME_ACCENT));

    drawMeter(fox, level, (int16_t)(layout.line2_pos.y + METER_H));

#ifdef CONFIG_GPS
    printMaxPosition(fox, layout.line4_pos);
#endif

    foxhunt_pitchRange(last_state.settings.foxPitch, &low, &high);
    if (last_state.settings.foxBeep)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s %u-%uHz",
                  last_state.settings.foxEar ? "Turn" : "Beep", low, high);
    else
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_DIM), "Beep off");
}

#endif // CONFIG_FOX_HUNT

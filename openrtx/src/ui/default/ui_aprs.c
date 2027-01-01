/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include "core/aprs_stations.h"
#include "core/gps.h"
#include "core/graphics.h"
#include "core/position.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"

#define MS_PER_S 1000U
#define S_PER_MIN 60U
#define S_PER_HOUR 3600U
#define METRES_PER_KM 1000U
#define METRES_PER_100M 100U
#define LINE_SIZE 40U
#define MICRODEGREES 1000000L ///< Microdegrees in a degree.
#define DECIMALS_DIVIDER 10L  ///< Microdegrees to the 5 decimals shown.

static struct aprs_station shown; ///< Station of the details screen.

static const uint16_t rows[] = {
#ifdef CONFIG_APRS_AUTO
    UI_APRS_BEACONS,
#endif
    SETTING_APRS_SSID,
    SETTING_APRS_DIGI,
    SETTING_APRS_FEC,
#ifdef CONFIG_PACKET_FAST
    SETTING_APRS_4800,
#endif
#ifdef CONFIG_APRS_AUTO
    SETTING_APRS_ACK,
    SETTING_APRS_PATH,
#endif
    SETTING_KISS_TX,
    SETTING_KISS_SERIAL,
};

const uint8_t ui_aprsSettingsNum = ARRAY_SIZE(rows);

uint16_t _ui_aprsSetting(const uint8_t row)
{
    return rows[row];
}

int _ui_aprsSettingName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ui_aprsSettingsNum)
        return -1;

    if (rows[index] == UI_APRS_BEACONS)
        snprintf(buf, max_len, "Beacons");
    else
        _ui_settingsListLabel(buf, max_len, rows[index]);

    return 0;
}

static int settingValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= ui_aprsSettingsNum)
        return -1;

    buf[0] = '\0';
    if (rows[index] != UI_APRS_BEACONS)
        _ui_settingsListValue(buf, max_len, rows[index]);

    return 0;
}

void _ui_drawAprsSettings(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "APRS");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_aprsSettingName, settingValue);
}

void _ui_aprsHeard(const struct aprs_station *heard)
{
    struct aprs_station entry = *heard;
    entry.heard = (uint32_t)getTick();
    aprsStations_heard(&entry);
}

size_t _ui_aprsCount(void)
{
    return aprsStations_list()->count;
}

const struct aprs_station_list *_ui_aprsStations(void)
{
    return aprsStations_list();
}

void _ui_aprsSelect(const size_t index)
{
    shown = aprsStations_list()->stations[index];
}

static void printAge(char *buf, const size_t size, const uint32_t heard)
{
    const uint32_t s = ((uint32_t)getTick() - heard) / MS_PER_S;
    if (s < S_PER_MIN)
        snprintf(buf, size, "%lus", (unsigned long)s);
    else if (s < S_PER_HOUR)
        snprintf(buf, size, "%lum", (unsigned long)(s / S_PER_MIN));
    else
        snprintf(buf, size, "%luh", (unsigned long)(s / S_PER_HOUR));
}

static int getEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= aprsStations_list()->count)
        return -1;

    sniprintf(buf, max_len, "%s", aprsStations_list()->stations[index].callsign);
    return 0;
}

static int getValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= aprsStations_list()->count)
        return -1;

    printAge(buf, max_len, aprsStations_list()->stations[index].heard);
    return 0;
}

void _ui_drawAprsStations(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "APRS stations");

    if (aprsStations_list()->count == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "None heard yet");
        return;
    }

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, getEntry,
                          getValue);
}

static void printRange(char *buf, const size_t size)
{
    struct position here;

    if (!shown.hasPosition) {
        snprintf(buf, size, "No position");
        return;
    }

    position_get(&here, &last_state.gps_data, &last_state.settings);
    if (here.source == POSITION_NONE) {
        snprintf(buf, size, "No GPS fix");
        return;
    }

    const uint32_t m = gps_distance(here.latitude, here.longitude,
                                    shown.latitude, shown.longitude);
    const uint16_t deg = gps_bearing(here.latitude, here.longitude,
                                     shown.latitude, shown.longitude);
    const char *from = (here.source == POSITION_FIXED) ? " fixed" : "";
    if (m < METRES_PER_KM)
        snprintf(buf, size, "%lum %udeg%s", (unsigned long)m, deg, from);
    else
        snprintf(buf, size, "%lu.%lukm %udeg%s",
                 (unsigned long)(m / METRES_PER_KM),
                 (unsigned long)((m % METRES_PER_KM) / METRES_PER_100M), deg,
                 from);
}

static void printCoordinate(char *buf, const size_t size,
                            const int32_t microdegrees)
{
    const int32_t whole = microdegrees / (int32_t)MICRODEGREES;
    int32_t fraction = microdegrees % (int32_t)MICRODEGREES;
    if (fraction < 0)
        fraction = -fraction;

    const char *sign = ((microdegrees < 0) && (whole == 0)) ? "-" : "";
    snprintf(buf, size, "%s%ld.%05ld", sign, (long)whole,
             (long)(fraction / DECIMALS_DIVIDER));
}

void _ui_drawAprsStation(void)
{
    char line[LINE_SIZE];
    char age[LINE_SIZE];

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", shown.callsign);

    printAge(age, sizeof(age), shown.heard);
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Heard %s ago", age);

    printRange(line, sizeof(line));
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", line);

    if (shown.hasPosition) {
        char lat[LINE_SIZE / 2];
        char lon[LINE_SIZE / 2];
        printCoordinate(lat, sizeof(lat), shown.latitude);
        printCoordinate(lon, sizeof(lon), shown.longitude);
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s %s", lat, lon);
    }

    gfx_print(layout.line4_pos, layout.line4_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "%s", shown.comment);
}

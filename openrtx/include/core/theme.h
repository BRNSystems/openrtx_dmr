/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef THEME_H
#define THEME_H

#include "core/graphics.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UI colour themes. A theme gives a colour to each role the UI draws with;
 * the UI asks for a role, never for a colour. Only colour displays apply a
 * theme: a 1-bit display always uses THEME_DEFAULT, which it already maps.
 */

/**
 * Themes, in the order the menu shows them. Stored in the settings.
 */
enum themeId {
    THEME_DEFAULT = 0, ///< White and amber on black, the original look.
    THEME_DARK,        ///< High contrast: white and yellow on black.
    THEME_LIGHT,       ///< Black and blue on white.
    THEME_NIGHT,       ///< Red on black, keeps night vision.
    THEME_MONO,        ///< White on black only.
    THEME_CUSTOM,      ///< Colours picked in the menu, from the palette.
    THEME_COUNT,       ///< Number of themes, not a theme.
};

/**
 * What a colour is used for.
 */
enum themeRole {
    THEME_BACKGROUND = 0, ///< Screen background, text on a highlight.
    THEME_TEXT,           ///< Normal text and lines.
    THEME_DIM,            ///< Greyed-out text, separators.
    THEME_ACCENT,         ///< Titles, logo, key labels.
    THEME_HIGHLIGHT,      ///< Bar under the selected menu entry.
    THEME_WARNING,        ///< Over a limit, errors, markers.
    THEME_BAR,            ///< Band scope and fox hunt bars.
    THEME_GOOD,           ///< Full battery, signal level.
    THEME_GRID,           ///< Empty cells of a graph.
    THEME_ROLES,          ///< Number of roles, not a role.
};

/**
 * Colours of the custom theme's palette, stored per role in the settings.
 */
enum themePalette {
    PALETTE_BLACK = 0,  ///< 0, 0, 0
    PALETTE_WHITE,      ///< 255, 255, 255
    PALETTE_GREY,       ///< 60, 60, 60
    PALETTE_CHARCOAL,   ///< 40, 40, 40
    PALETTE_LIGHT_GREY, ///< 160, 160, 160
    PALETTE_RED,        ///< 255, 0, 0
    PALETTE_DARK_RED,   ///< 128, 0, 0
    PALETTE_GREEN,      ///< 0, 200, 0
    PALETTE_LIME,       ///< 0, 255, 0
    PALETTE_DARK_GREEN, ///< 0, 120, 0
    PALETTE_BLUE,       ///< 0, 0, 255
    PALETTE_NAVY,       ///< 0, 0, 160
    PALETTE_YELLOW,     ///< 255, 255, 0
    PALETTE_AMBER,      ///< 250, 180, 19
    PALETTE_ORANGE,     ///< 255, 128, 0
    PALETTE_CYAN,       ///< 0, 255, 255
    PALETTE_MAGENTA,    ///< 255, 0, 255
    PALETTE_PINK,       ///< 255, 128, 192
    PALETTE_COLORS,     ///< Number of colours, not a colour.
};

/**
 * Lowest text-on-background contrast of a usable theme, as a contrast
 * ratio times 100. A custom theme below it is not applied, so a bad pick
 * cannot leave the menu unreadable.
 */
#define THEME_MIN_CONTRAST 450

/**
 * A colour for each enum themeRole.
 */
struct theme {
    color_t color[THEME_ROLES]; ///< Indexed by enum themeRole.
};

/**
 * Get a built-in theme.
 *
 * @param id: enum themeId, THEME_CUSTOM excluded.
 * @return the theme, NULL for THEME_CUSTOM or an unknown id.
 */
const struct theme *theme_get(uint8_t id);

/**
 * Make a theme the current one. Called with the settings each time the UI
 * redraws, so a change from the menu, the settings file or the host link
 * shows on the next frame. An unknown id, a custom theme whose text does
 * not reach THEME_MIN_CONTRAST, or a 1-bit display gives THEME_DEFAULT.
 *
 * @param id: enum themeId.
 * @param picks: palette index per role, used for THEME_CUSTOM.
 */
void theme_apply(uint8_t id, const uint8_t picks[THEME_ROLES]);

/**
 * Colour of a role in the current theme.
 *
 * @param role: enum themeRole.
 * @return the colour.
 */
color_t theme_color(enum themeRole role);

/**
 * Colour of a palette entry.
 *
 * @param index: enum themePalette; out of range gives black.
 * @return the colour.
 */
color_t theme_paletteColor(uint8_t index);

/**
 * Name of a palette entry, for the menu.
 *
 * @param index: enum themePalette.
 * @return the name, "?" when out of range.
 */
const char *theme_paletteName(uint8_t index);

/**
 * Name of a theme, for the menu.
 *
 * @param id: enum themeId.
 * @return the name, "?" when out of range.
 */
const char *theme_name(uint8_t id);

/**
 * Name of a role, for the menu.
 *
 * @param role: enum themeRole.
 * @return the name, "?" when out of range.
 */
const char *theme_roleName(uint8_t role);

/**
 * Contrast between two colours, from their relative luminance with a
 * gamma of 2: (lighter + 0.05) / (darker + 0.05).
 *
 * @param a: first colour.
 * @param b: second colour.
 * @return the contrast ratio times 100, from 100 to 2100.
 */
uint16_t theme_contrast(color_t a, color_t b);

#ifdef __cplusplus
}
#endif

#endif // THEME_H

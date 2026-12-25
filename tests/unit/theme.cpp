/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "core/settings.h"
#include "core/theme.h"

/// Lowest contrast of the accent and warning colours, times 100.
static constexpr uint16_t MIN_SIGNAL_CONTRAST = 300;

static bool sameColor(const color_t a, const color_t b)
{
    return (a.r == b.r) && (a.g == b.g) && (a.b == b.b) && (a.alpha == b.alpha);
}

static void applyCustom(const uint8_t bg, const uint8_t text)
{
    uint8_t picks[THEME_ROLES];

    memcpy(picks, default_settings.themeCustom, sizeof(picks));
    picks[THEME_BACKGROUND] = bg;
    picks[THEME_TEXT] = text;
    theme_apply(THEME_CUSTOM, picks);
}

TEST_CASE("Every built-in theme fills every role", "[theme]")
{
    for (uint8_t id = 0; id < THEME_CUSTOM; id++) {
        const struct theme *t = theme_get(id);
        REQUIRE(t != nullptr);
        REQUIRE(strcmp(theme_name(id), "?") != 0);
        for (uint8_t r = 0; r < THEME_ROLES; r++)
            REQUIRE(t->color[r].alpha == 255);
    }

    REQUIRE(theme_get(THEME_CUSTOM) == nullptr);
    REQUIRE(theme_get(THEME_COUNT) == nullptr);
    REQUIRE(strcmp(theme_name(THEME_CUSTOM), "Custom") == 0);
    REQUIRE(strcmp(theme_name(THEME_COUNT), "?") == 0);

    for (uint8_t r = 0; r < THEME_ROLES; r++)
        REQUIRE(strcmp(theme_roleName(r), "?") != 0);
    for (uint8_t p = 0; p < PALETTE_COLORS; p++) {
        REQUIRE(strcmp(theme_paletteName(p), "?") != 0);
        REQUIRE(theme_paletteColor(p).alpha == 255);
    }
}

TEST_CASE("Built-in themes are readable", "[theme]")
{
    for (uint8_t id = 0; id < THEME_CUSTOM; id++) {
        const struct theme *t = theme_get(id);
        const color_t bg = t->color[THEME_BACKGROUND];

        INFO("theme " << theme_name(id));
        REQUIRE(theme_contrast(t->color[THEME_TEXT], bg) >= THEME_MIN_CONTRAST);
        // Selected text is drawn in the background colour on the bar
        REQUIRE(theme_contrast(t->color[THEME_HIGHLIGHT], bg)
                >= THEME_MIN_CONTRAST);
        REQUIRE(theme_contrast(t->color[THEME_ACCENT], bg)
                >= MIN_SIGNAL_CONTRAST);
        REQUIRE(theme_contrast(t->color[THEME_WARNING], bg)
                >= MIN_SIGNAL_CONTRAST);
    }
}

TEST_CASE("Contrast ratio", "[theme]")
{
    const color_t black = theme_paletteColor(PALETTE_BLACK);
    const color_t white = theme_paletteColor(PALETTE_WHITE);

    REQUIRE(theme_contrast(white, black) == 2100);
    REQUIRE(theme_contrast(black, white) == 2100);
    REQUIRE(theme_contrast(black, black) == 100);
}

TEST_CASE("Theme lookup follows the selection", "[theme]")
{
    const struct theme *def = theme_get(THEME_DEFAULT);
    const struct theme *light = theme_get(THEME_LIGHT);

    SECTION("Default is the original look")
    {
        theme_apply(THEME_DEFAULT, default_settings.themeCustom);
        const color_t amber = { 250, 180, 19, 255 };
        const color_t white = { 255, 255, 255, 255 };
        REQUIRE(sameColor(theme_color(THEME_ACCENT), amber));
        REQUIRE(sameColor(theme_color(THEME_TEXT), white));
    }

    SECTION("A built-in theme")
    {
        theme_apply(THEME_LIGHT, default_settings.themeCustom);
        for (uint8_t r = 0; r < THEME_ROLES; r++)
            REQUIRE(sameColor(theme_color((enum themeRole)r), light->color[r]));
    }

    SECTION("An unknown id gives the default")
    {
        theme_apply(THEME_LIGHT, default_settings.themeCustom);
        theme_apply(THEME_COUNT + 1, default_settings.themeCustom);
        REQUIRE(sameColor(theme_color(THEME_BACKGROUND),
                          def->color[THEME_BACKGROUND]));
    }

    SECTION("The default custom picks match the default theme")
    {
        theme_apply(THEME_CUSTOM, default_settings.themeCustom);
        for (uint8_t r = 0; r < THEME_ROLES; r++)
            REQUIRE(sameColor(theme_color((enum themeRole)r), def->color[r]));
    }

    SECTION("A readable custom theme is applied")
    {
        applyCustom(PALETTE_NAVY, PALETTE_YELLOW);
        REQUIRE(sameColor(theme_color(THEME_BACKGROUND),
                          theme_paletteColor(PALETTE_NAVY)));
        REQUIRE(sameColor(theme_color(THEME_TEXT),
                          theme_paletteColor(PALETTE_YELLOW)));
    }

    SECTION("An unreadable custom theme falls back to the default")
    {
        applyCustom(PALETTE_WHITE, PALETTE_WHITE);
        REQUIRE(sameColor(theme_color(THEME_TEXT), def->color[THEME_TEXT]));
        applyCustom(PALETTE_BLACK, PALETTE_CHARCOAL);
        REQUIRE(sameColor(theme_color(THEME_TEXT), def->color[THEME_TEXT]));
    }

    SECTION("An out of range pick is black")
    {
        applyCustom(PALETTE_COLORS, PALETTE_WHITE);
        REQUIRE(sameColor(theme_color(THEME_BACKGROUND),
                          theme_paletteColor(PALETTE_BLACK)));
    }

    theme_apply(THEME_DEFAULT, default_settings.themeCustom);
}

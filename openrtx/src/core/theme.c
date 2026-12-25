/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/theme.h"
#include "core/utils.h"
#include "hwconfig.h"

#define RGB(r, g, b) { (r), (g), (b), 255 }

/// Luminance weights of red, green and blue, out of LUMA_SCALE.
#define LUMA_R 2126
#define LUMA_G 7152
#define LUMA_B 722
#define LUMA_SCALE 10000
/// Luminance of white: 255 squared, gamma 2.
#define LUMA_WHITE 65025
/// The 0.05 flare term of the contrast ratio, in LUMA_WHITE units.
#define LUMA_FLARE (LUMA_WHITE / 20)

// clang-format off
static const struct theme themes[THEME_CUSTOM] = {
    [THEME_DEFAULT] = { .color = {
        [THEME_BACKGROUND] = RGB(0, 0, 0),
        [THEME_TEXT]       = RGB(255, 255, 255),
        [THEME_DIM]        = RGB(60, 60, 60),
        [THEME_ACCENT]     = RGB(250, 180, 19),
        [THEME_HIGHLIGHT]  = RGB(255, 255, 255),
        [THEME_WARNING]    = RGB(255, 0, 0),
        [THEME_BAR]        = RGB(0, 200, 0),
        [THEME_GOOD]       = RGB(0, 255, 0),
        [THEME_GRID]       = RGB(40, 40, 40),
    } },
    [THEME_DARK] = { .color = {
        [THEME_BACKGROUND] = RGB(0, 0, 0),
        [THEME_TEXT]       = RGB(255, 255, 255),
        [THEME_DIM]        = RGB(160, 160, 160),
        [THEME_ACCENT]     = RGB(255, 255, 0),
        [THEME_HIGHLIGHT]  = RGB(255, 255, 0),
        [THEME_WARNING]    = RGB(255, 64, 64),
        [THEME_BAR]        = RGB(0, 255, 0),
        [THEME_GOOD]       = RGB(0, 255, 0),
        [THEME_GRID]       = RGB(80, 80, 80),
    } },
    [THEME_LIGHT] = { .color = {
        [THEME_BACKGROUND] = RGB(255, 255, 255),
        [THEME_TEXT]       = RGB(0, 0, 0),
        [THEME_DIM]        = RGB(128, 128, 128),
        [THEME_ACCENT]     = RGB(0, 0, 160),
        [THEME_HIGHLIGHT]  = RGB(0, 0, 160),
        [THEME_WARNING]    = RGB(200, 0, 0),
        [THEME_BAR]        = RGB(0, 140, 0),
        [THEME_GOOD]       = RGB(0, 140, 0),
        [THEME_GRID]       = RGB(210, 210, 210),
    } },
    [THEME_NIGHT] = { .color = {
        [THEME_BACKGROUND] = RGB(0, 0, 0),
        [THEME_TEXT]       = RGB(255, 0, 0),
        [THEME_DIM]        = RGB(110, 0, 0),
        [THEME_ACCENT]     = RGB(255, 60, 0),
        [THEME_HIGHLIGHT]  = RGB(255, 0, 0),
        [THEME_WARNING]    = RGB(255, 120, 0),
        [THEME_BAR]        = RGB(200, 0, 0),
        [THEME_GOOD]       = RGB(200, 0, 0),
        [THEME_GRID]       = RGB(40, 0, 0),
    } },
    [THEME_MONO] = { .color = {
        [THEME_BACKGROUND] = RGB(0, 0, 0),
        [THEME_TEXT]       = RGB(255, 255, 255),
        [THEME_DIM]        = RGB(255, 255, 255),
        [THEME_ACCENT]     = RGB(255, 255, 255),
        [THEME_HIGHLIGHT]  = RGB(255, 255, 255),
        [THEME_WARNING]    = RGB(255, 255, 255),
        [THEME_BAR]        = RGB(255, 255, 255),
        [THEME_GOOD]       = RGB(255, 255, 255),
        [THEME_GRID]       = RGB(0, 0, 0),
    } },
};

static const color_t palette[PALETTE_COLORS] = {
    [PALETTE_BLACK]      = RGB(0, 0, 0),
    [PALETTE_WHITE]      = RGB(255, 255, 255),
    [PALETTE_GREY]       = RGB(60, 60, 60),
    [PALETTE_CHARCOAL]   = RGB(40, 40, 40),
    [PALETTE_LIGHT_GREY] = RGB(160, 160, 160),
    [PALETTE_RED]        = RGB(255, 0, 0),
    [PALETTE_DARK_RED]   = RGB(128, 0, 0),
    [PALETTE_GREEN]      = RGB(0, 200, 0),
    [PALETTE_LIME]       = RGB(0, 255, 0),
    [PALETTE_DARK_GREEN] = RGB(0, 120, 0),
    [PALETTE_BLUE]       = RGB(0, 0, 255),
    [PALETTE_NAVY]       = RGB(0, 0, 160),
    [PALETTE_YELLOW]     = RGB(255, 255, 0),
    [PALETTE_AMBER]      = RGB(250, 180, 19),
    [PALETTE_ORANGE]     = RGB(255, 128, 0),
    [PALETTE_CYAN]       = RGB(0, 255, 255),
    [PALETTE_MAGENTA]    = RGB(255, 0, 255),
    [PALETTE_PINK]       = RGB(255, 128, 192),
};

static const char *const paletteNames[PALETTE_COLORS] = {
    [PALETTE_BLACK]      = "Black",
    [PALETTE_WHITE]      = "White",
    [PALETTE_GREY]       = "Grey",
    [PALETTE_CHARCOAL]   = "Charcoal",
    [PALETTE_LIGHT_GREY] = "Light grey",
    [PALETTE_RED]        = "Red",
    [PALETTE_DARK_RED]   = "Dark red",
    [PALETTE_GREEN]      = "Green",
    [PALETTE_LIME]       = "Lime",
    [PALETTE_DARK_GREEN] = "Dark green",
    [PALETTE_BLUE]       = "Blue",
    [PALETTE_NAVY]       = "Navy",
    [PALETTE_YELLOW]     = "Yellow",
    [PALETTE_AMBER]      = "Amber",
    [PALETTE_ORANGE]     = "Orange",
    [PALETTE_CYAN]       = "Cyan",
    [PALETTE_MAGENTA]    = "Magenta",
    [PALETTE_PINK]       = "Pink",
};

static const char *const themeNames[THEME_COUNT] = {
    [THEME_DEFAULT] = "Default",
    [THEME_DARK]    = "Dark",
    [THEME_LIGHT]   = "Light",
    [THEME_NIGHT]   = "Night",
    [THEME_MONO]    = "Mono",
    [THEME_CUSTOM]  = "Custom",
};

static const char *const roleNames[THEME_ROLES] = {
    [THEME_BACKGROUND] = "Background",
    [THEME_TEXT]       = "Text",
    [THEME_DIM]        = "Dim",
    [THEME_ACCENT]     = "Accent",
    [THEME_HIGHLIGHT]  = "Highlight",
    [THEME_WARNING]    = "Warning",
    [THEME_BAR]        = "Bars",
    [THEME_GOOD]       = "Good",
    [THEME_GRID]       = "Grid",
};
// clang-format on

#ifndef CONFIG_PIX_FMT_BW
static struct theme custom;
#endif
static const struct theme *current = &themes[THEME_DEFAULT];

const struct theme *theme_get(uint8_t id)
{
    if (id >= ARRAY_SIZE(themes))
        return NULL;

    return &themes[id];
}

#ifdef CONFIG_PIX_FMT_BW
void theme_apply(uint8_t id, const uint8_t picks[THEME_ROLES])
{
    (void)id;
    (void)picks;
}
#else
void theme_apply(uint8_t id, const uint8_t picks[THEME_ROLES])
{
    if (id != THEME_CUSTOM) {
        current = theme_get(id);
        if (current == NULL)
            current = &themes[THEME_DEFAULT];
        return;
    }

    for (size_t i = 0; i < THEME_ROLES; i++)
        custom.color[i] = theme_paletteColor(picks[i]);

    const uint16_t contrast = theme_contrast(custom.color[THEME_TEXT],
                                             custom.color[THEME_BACKGROUND]);
    if (contrast < THEME_MIN_CONTRAST)
        current = &themes[THEME_DEFAULT];
    else
        current = &custom;
}
#endif

color_t theme_color(enum themeRole role)
{
    return current->color[role];
}

color_t theme_paletteColor(uint8_t index)
{
    if (index >= PALETTE_COLORS)
        index = PALETTE_BLACK;

    return palette[index];
}

const char *theme_paletteName(uint8_t index)
{
    if (index >= PALETTE_COLORS)
        return "?";

    return paletteNames[index];
}

const char *theme_name(uint8_t id)
{
    if (id >= THEME_COUNT)
        return "?";

    return themeNames[id];
}

const char *theme_roleName(uint8_t role)
{
    if (role >= THEME_ROLES)
        return "?";

    return roleNames[role];
}

static uint32_t luminance(const color_t c)
{
    const uint32_t r = (uint32_t)c.r * c.r;
    const uint32_t g = (uint32_t)c.g * c.g;
    const uint32_t b = (uint32_t)c.b * c.b;

    return ((LUMA_R * r) + (LUMA_G * g) + (LUMA_B * b)) / LUMA_SCALE;
}

uint16_t theme_contrast(color_t a, color_t b)
{
    uint32_t hi = luminance(a) + LUMA_FLARE;
    uint32_t lo = luminance(b) + LUMA_FLARE;

    if (lo > hi) {
        const uint32_t t = hi;
        hi = lo;
        lo = t;
    }

    return (uint16_t)((hi * 100) / lo);
}

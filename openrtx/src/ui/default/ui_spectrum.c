/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_AUDIO_SPECTRUM

#include "core/audio_spectrum.h"
#include "core/graphics.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdlib.h>

/*
 * Tools > More tools > Audio spectrum, docs/specs/comfort.md.
 */

#define GRAPH_X 24
#define GRAPH_Y 24
#define GRAPH_HEIGHT 72
#define TEXT_FONT FONT_SIZE_6PT
#define BINS_PER_KHZ ((SPECTRUM_BINS * 1000) / (SPECTRUM_RATE / 2))
#define DB_STEP 20
#define LOUD_DB (-60) ///< Below it no frequency is told.

/**
 * The page, on the heap while it is open.
 */
struct spectrumPage {
    struct audioSpectrum spectrum;
    bool held;
};

static struct spectrumPage *page;

static int enter(void)
{
    page = calloc(1, sizeof(*page));
    if (page == NULL)
        return -ENOMEM;

    if (audioSpectrum_open() < 0) {
        free(page);
        page = NULL;
        return -ENOMEM;
    }

    return 0;
}

static void leave(void)
{
    audioSpectrum_close();
    free(page);
    page = NULL;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & KEY_ENTER)
        page->held = !page->held;
    else if (msg.keys & KEY_STAR)
        state.settings.spectrumPeaks = !state.settings.spectrumPeaks;

    return true;
}

static bool tick(void)
{
    return !page->held && audioSpectrum_update(&page->spectrum);
}

static int16_t levelY(const int8_t db)
{
    return (int16_t)(GRAPH_Y + ((db * GRAPH_HEIGHT) / SPECTRUM_FLOOR));
}

static void drawGrid(void)
{
    const color_t color = theme_color(THEME_GRID);

    for (int db = 0; db > SPECTRUM_FLOOR; db -= DB_STEP) {
        const int16_t y = levelY((int8_t)db);
        const point_t left = { GRAPH_X, y };
        const point_t right = { GRAPH_X + SPECTRUM_BINS - 1, y };
        const point_t label = { 2, (int16_t)(y + 3) };
        gfx_drawLine(left, right, color);
        gfx_print(label, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_DIM),
                  "%d", db);
    }

    for (int khz = 0; khz < (SPECTRUM_BINS / BINS_PER_KHZ); khz++) {
        const int16_t x = (int16_t)(GRAPH_X + (khz * BINS_PER_KHZ));
        const point_t top = { x, GRAPH_Y };
        const point_t bottom = { x, GRAPH_Y + GRAPH_HEIGHT };
        const point_t label = { x, GRAPH_Y + GRAPH_HEIGHT + 9 };
        gfx_drawLine(top, bottom, color);
        gfx_print(label, TEXT_FONT, TEXT_ALIGN_LEFT, theme_color(THEME_DIM),
                  "%dk", khz);
    }
}

static void drawSpectrum(const struct audioSpectrum *s)
{
    const bool peaks = last_state.settings.spectrumPeaks;

    for (int16_t i = 0; i < SPECTRUM_BINS; i++) {
        const int16_t y = levelY(s->level[i]);
        const point_t top = { (int16_t)(GRAPH_X + i), y };
        const point_t peak = { top.x, levelY(s->peak[i]) };
        const uint16_t height = (uint16_t)(GRAPH_Y + GRAPH_HEIGHT - y);

        if (height > 0)
            gfx_drawRect(top, 1, height, theme_color(THEME_BAR), true);
        if (peaks)
            gfx_setPixel(peak, theme_color(THEME_ACCENT));
    }
}

static void draw(void)
{
    const struct audioSpectrum *s = &page->spectrum;

    if (last_state.channel.mode != OPMODE_FM) {
        _ui_fieldMessage("Audio spectrum", "Only in FM");
        return;
    }

    drawGrid();
    if (s->strongest == 0) {
        _ui_fieldTitle("Waiting for audio");
        return;
    }

    drawSpectrum(s);
    const int8_t level =
        s->level[(s->strongest * SPECTRUM_SAMPLES) / SPECTRUM_RATE];
    if (level > LOUD_DB)
        _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(),
                        "%u Hz  %d dB", s->strongest, level);
    else
        _ui_fieldTitle("Audio spectrum");
    _ui_printFitted(layout.bottom_pos, TEXT_FONT, TEXT_ALIGN_CENTER,
                    theme_color(THEME_DIM), _ui_lineWidth(),
                    "Enter: %s  *: peaks", page->held ? "go on" : "hold");
}

const struct fieldTool ui_spectrumTool = {
    .name = "Audio spectrum",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_AUDIO_SPECTRUM

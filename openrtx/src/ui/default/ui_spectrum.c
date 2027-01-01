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
 * Tools > More tools > Audio spectrum, Audio scope and Tone counter,
 * docs/specs/comfort.md: three views of the same audio.
 */

#define GRAPH_X 24
#define GRAPH_Y 24
#define GRAPH_HEIGHT 72
#define TEXT_FONT FONT_SIZE_6PT
#define BINS_PER_KHZ ((SPECTRUM_BINS * 1000) / (SPECTRUM_RATE / 2))
#define DB_STEP 20
#define WAVE_WIDTH 156
#define WAVE_X 2
#define WAVE_MIDDLE (GRAPH_Y + (GRAPH_HEIGHT / 2))
#define WAVE_LEAST 400      ///< Smaller signals do not fill the screen.
#define ZOOMS 3U            ///< Of the scope: 1, 2 and 4 pixels a sample.
#define TRIGGER_SAMPLES 100 ///< Searched for a rise through zero.
#define LOUD_DB (-60)       ///< Below it no frequency is told.

/**
 * The page, on the heap while it is open.
 */
struct spectrumPage {
    struct audioSpectrum spectrum;
    uint8_t zoom; ///< Of the scope.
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
    else if ((msg.keys & KEY_UP) && (page->zoom < (ZOOMS - 1U)))
        page->zoom++;
    else if ((msg.keys & KEY_DOWN) && (page->zoom > 0U))
        page->zoom--;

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

/*
 * Whether there is audio to show. Else it says why not.
 */
static bool hasAudio(const char *name)
{
    if (last_state.channel.mode != OPMODE_FM)
        _ui_fieldMessage(name, "Only in FM");
    else if (page->spectrum.strongest == 0)
        _ui_fieldTitle("Waiting for audio");
    else
        return true;

    return false;
}

static void drawKeys(const char *more)
{
    _ui_printFitted(layout.bottom_pos, TEXT_FONT, TEXT_ALIGN_CENTER,
                    theme_color(THEME_DIM), _ui_lineWidth(), "Enter: %s%s",
                    page->held ? "go on" : "hold", more);
}

static void drawSpectrumPage(void)
{
    const struct audioSpectrum *s = &page->spectrum;

    if (!hasAudio("Audio spectrum"))
        return;

    drawGrid();
    drawSpectrum(s);
    const int8_t level =
        s->level[(s->strongest * SPECTRUM_SAMPLES) / SPECTRUM_RATE];
    if (level > LOUD_DB)
        _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(),
                        "%u Hz  %d dB", s->strongest, level);
    else
        _ui_fieldTitle("Audio spectrum");
    drawKeys("  *: peaks");
}

/*
 * First sample shown: a rise through zero, so that a tone stands still.
 */
static size_t findTrigger(const int16_t *wave)
{
    for (size_t i = 1; i < TRIGGER_SAMPLES; i++) {
        if ((wave[i - 1] < 0) && (wave[i] >= 0))
            return i;
    }

    return 0;
}

static int32_t findPeak(const int16_t *wave)
{
    int32_t peak = 0;

    for (size_t i = 0; i < SPECTRUM_SAMPLES; i++)
        peak = (abs(wave[i]) > peak) ? abs(wave[i]) : peak;

    return peak;
}

static void drawWave(const int32_t peak)
{
    const int16_t *wave = page->spectrum.wave;
    const int32_t full = (peak > WAVE_LEAST) ? peak : WAVE_LEAST;
    const size_t start = findTrigger(wave);
    const int16_t step = (int16_t)(1 << page->zoom);
    point_t from = { 0 };

    for (int16_t i = 0; (i * step) < WAVE_WIDTH; i++) {
        const int32_t high = (wave[start + (size_t)i] * (GRAPH_HEIGHT / 2))
                           / full;
        const point_t to = { (int16_t)(WAVE_X + (i * step)),
                             (int16_t)(WAVE_MIDDLE - high) };
        if (i > 0)
            gfx_drawLine(from, to, theme_color(THEME_BAR));
        from = to;
    }
}

static void drawScopePage(void)
{
    if (!hasAudio("Audio scope"))
        return;

    const int32_t peak = findPeak(page->spectrum.wave);
    const uint8_t zoom = page->zoom;
    // A mark each 4 ms, and the line of zero
    for (int16_t x = WAVE_X; x < (WAVE_X + WAVE_WIDTH); x += (32 << zoom)) {
        const point_t top = { x, GRAPH_Y };
        const point_t bottom = { x, GRAPH_Y + GRAPH_HEIGHT };
        gfx_drawLine(top, bottom, theme_color(THEME_GRID));
    }
    const point_t left = { WAVE_X, WAVE_MIDDLE };
    const point_t right = { WAVE_X + WAVE_WIDTH, WAVE_MIDDLE };
    gfx_drawLine(left, right, theme_color(THEME_DIM));
    drawWave(peak);

    _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "4 ms  %lu %%",
                    (unsigned long)((peak * 100) / INT16_MAX));
    drawKeys("  Up: zoom");
}

static void drawTonePage(void)
{
    const uint32_t tone = page->spectrum.tone;

    if (!hasAudio("Tone counter"))
        return;

    _ui_fieldTitle("Tone counter");
    if (tone == 0)
        gfx_print(layout.line2_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_DIM), "- Hz");
    else
        gfx_print(layout.line2_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%lu.%lu Hz",
                  (unsigned long)(tone / 10U), (unsigned long)(tone % 10U));
    drawKeys("");
}

const struct fieldTool ui_spectrumTool = {
    .name = "Audio spectrum",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = drawSpectrumPage,
    .tick = tick,
};

const struct fieldTool ui_audioScopeTool = {
    .name = "Audio scope",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = drawScopePage,
    .tick = tick,
};

const struct fieldTool ui_toneTool = {
    .name = "Tone counter",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = drawTonePage,
    .tick = tick,
};

#endif // CONFIG_AUDIO_SPECTRUM

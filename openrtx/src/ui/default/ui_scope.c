/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_BAND_SCOPE

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/converter.h"
#include "core/scan.h"
#include "core/scope.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

#define WATERFALL_ROWS 28 ///< Sweeps kept for the waterfall.
#define PLOT_TOP_GAP 1    ///< Rows between the top bar and the bars.
#define WATERFALL_GAP 2   ///< Rows between the bars and the waterfall.
#define SHADE_STEPS 765   ///< Waterfall colour steps, 3 x 255.
#define HZ_PER_KHZ 1000U
#define HZ_PER_MHZ 1000000U
#define CAPTURE_OPEN_MS 500 ///< For the squelch to open on a signal.
#define TEXT_SIZE 24 ///< Longest line of text, terminated.

/**
 * What the scope screen shows, on the heap while the screen is open.
 */
struct scopeView {
    struct scopeSweep sweep;                     ///< Last sweep shown.
    freq_t center;                               ///< Centre frequency.
    int8_t peak[SCOPE_BINS_MAX];                 ///< Peak hold per bin.
    int8_t rows[WATERFALL_ROWS][SCOPE_BINS_MAX]; ///< Waterfall sweeps.
    uint8_t head;                                ///< Row of the newest.
    uint8_t rowCount;                            ///< Rows filled.
    uint8_t marker;                              ///< Bin of the marker.
    bool manualMarker;                           ///< Marker moved by key.
    bool hasSweep;                               ///< sweep is valid.
    bool captured;                               ///< Listens by itself.
    bool heard;                                  ///< Squelch was open.
    uint8_t captureBin;                          ///< Bin listened on.
    int16_t captureLevel;                        ///< Level of a signal, dBm.
    long long heardAt;                           ///< Last heard, ms.
    struct scopeIgnore ignore;                   ///< Signals left alone.
};

/*
 * Forget what was measured with another step, bin count or centre.
 */
static void resetView(struct scopeView *view)
{
    memset(view->peak, SCOPE_NO_LEVEL, sizeof(view->peak));
    view->head = 0;
    view->rowCount = 0;
    view->manualMarker = false;
    view->hasSweep = false;
    view->captured = false;
    memset(&view->ignore, 0, sizeof(view->ignore));
}

static bool sameGeometry(const struct scopeSweep *sweep)
{
    const uint32_t step = scope_stepHz(state.settings.scopeStep);
    const uint8_t bins = scope_binCount(state.settings.scopeBins);

    return (sweep->step == step) && (sweep->bins == bins)
        && (sweep->first == scope_firstFreq(state.scopeCenter, step, bins));
}

static freq_t markerFreq(const struct scopeView *view)
{
    return scope_binFreq(&view->sweep, view->marker);
}

/*
 * Configure the rtx for a sweep around the centre, or for listening.
 */
static void retune(const struct scopeView *view, bool *sync_rtx)
{
    state.scopeFreq = state.scopeListen ? markerFreq(view) : state.scopeCenter;
    *sync_rtx = true;
}

/*
 * Centre the scope, and the VFO when the scope was opened from it, on the
 * marker rounded to the step.
 */
static void recenter(struct scopeView *view, const ui_state_t *ui_state,
                     bool *sync_rtx)
{
    const freq_t freq = scope_roundToStep(markerFreq(view), view->sweep.step);

    if (!scope_inBand(freq, platform_getHwInfo()))
        return;

    if (ui_state->last_main_state == MAIN_VFO) {
        const int64_t shift = (int64_t)state.channel.tx_frequency
                            - (int64_t)state.channel.rx_frequency;
        state.channel.rx_frequency = freq;
        state.channel.tx_frequency = (freq_t)((int64_t)freq + shift);
    }

    state.scopeCenter = freq;
    state.scopeListen = false;
    resetView(view);
    retune(view, sync_rtx);
}

static void toggleListen(struct scopeView *view, bool *sync_rtx)
{
    // Not this signal: sweep on, and leave it alone until it is gone
    if (view->captured)
        scope_ignore(&view->ignore, view->captureBin);
    view->captured = false;

    if (!state.scopeListen
        && !scope_inBand(markerFreq(view), platform_getHwInfo()))
        return;

    state.scopeListen = !state.scopeListen;
    retune(view, sync_rtx);
}

/*
 * Listen on a signal of the last sweep, if there is one.
 */
static void captureSignal(struct scopeView *view, bool *sync_rtx)
{
    const uint8_t margin = scope_captureDb(state.settings.scopeCapture);
    const struct scopeSweep *sweep = &view->sweep;

    if (margin == 0)
        return;

    view->captureLevel = scope_noise(sweep->level, sweep->bins) + margin;
    const int bin = scope_capture(&view->ignore, sweep->level, sweep->bins,
                                  view->captureLevel);
    if (bin < 0)
        return;

    view->captured = true;
    view->heard = false;
    view->heardAt = getTick();
    view->captureBin = (uint8_t)bin;
    view->marker = (uint8_t)bin;
    view->manualMarker = false;
    state.scopeListen = true;
    retune(view, sync_rtx);
}

/*
 * Sweep on when the signal is gone for the scan hang time, or when it does
 * not open the squelch at all.
 */
static void followCapture(struct scopeView *view, bool *sync_rtx)
{
    const long long now = getTick();
    const long long hang = view->heard ? (state.settings.scanHang
                                          * SCAN_SETTING_STEP_MS) :
                                         CAPTURE_OPEN_MS;

    if (rtx_rxSquelchOpen()
        && (rtx_getRssi() >= (view->captureLevel - SCOPE_CAPTURE_HYST))) {
        view->heard = true;
        view->heardAt = now;
        return;
    }

    if ((now - view->heardAt) < hang)
        return;

    if (!view->heard)
        scope_ignore(&view->ignore, view->captureBin);
    view->captured = false;
    state.scopeListen = false;
    retune(view, sync_rtx);
}

/*
 * Put the marker on the strongest bin, of the peak hold when it is shown so
 * a signal that comes and goes is found too, and re-centre on it.
 */
static void recenterStrongest(struct scopeView *view,
                              const ui_state_t *ui_state, bool *sync_rtx)
{
    const int8_t *level = view->peak;

    if (state.settings.scopePeaksOff)
        level = view->sweep.level;

    const int strongest = scope_strongest(level, view->sweep.bins);

    if (strongest < 0)
        return;

    view->marker = (uint8_t)strongest;
    recenter(view, ui_state, sync_rtx);
}

static void moveMarker(struct scopeView *view, const int8_t delta)
{
    const int16_t next = (int16_t)view->marker + delta;

    if ((next < 0) || (next >= view->sweep.bins))
        return;

    view->marker = (uint8_t)next;
    view->manualMarker = true;
}

/*
 * Change a setting of the sweep geometry, as an index into a table of
 * count entries, stopping at the ends.
 */
static bool stepIndex(uint8_t *index, const uint8_t count, const int8_t delta)
{
    const int16_t next = (int16_t)(*index) + delta;

    if ((next < 0) || (next >= count))
        return false;

    *index = (uint8_t)next;
    return true;
}

static void changeGeometry(struct scopeView *view, bool *sync_rtx)
{
    state.scopeListen = false;
    resetView(view);
    retune(view, sync_rtx);
}

int _ui_scopeEnter(ui_state_t *ui_state, const freq_t center, bool *sync_rtx)
{
    struct scopeView *view = malloc(sizeof(struct scopeView));
    if (view == NULL)
        return -ENOMEM;

    state.scopeCenter = center;
    view->marker = 0;
    resetView(view);
    ui_state->scope = view;

    state.scopeActive = true;
    state.scopeListen = false;
    retune(view, sync_rtx);

    return 0;
}

void _ui_scopeExit(ui_state_t *ui_state, bool *sync_rtx)
{
    free(ui_state->scope);
    ui_state->scope = NULL;

    state.scopeActive = false;
    state.scopeListen = false;
    *sync_rtx = true;
}

/*
 * Step a geometry setting with a pair of keys, down and up.
 */
static void changeSetting(struct scopeView *view, uint8_t *setting,
                          const uint8_t count, const int8_t delta,
                          bool *sync_rtx)
{
    uint8_t index = *setting;

    if (!stepIndex(&index, count, delta))
        return;

    *setting = index;
    changeGeometry(view, sync_rtx);
}

void _ui_scopeKey(ui_state_t *ui_state, const kbd_msg_t msg, bool *sync_rtx)
{
    struct scopeView *view = ui_state->scope;

    if (msg.keys & (KEY_UP | KNOB_RIGHT)) {
        moveMarker(view, 1);
    } else if (msg.keys & (KEY_DOWN | KNOB_LEFT)) {
        moveMarker(view, -1);
    } else if (msg.keys & KEY_0) {
        view->manualMarker = false;
    } else if (msg.keys & KEY_ENTER) {
        if (view->hasSweep)
            recenter(view, ui_state, sync_rtx);
    } else if (msg.keys & KEY_2) {
        if (view->hasSweep)
            recenterStrongest(view, ui_state, sync_rtx);
    } else if (msg.keys & KEY_5) {
        uint8_t step = state.settings.scopeStep;
        uint8_t bins = state.settings.scopeBins;
        scope_presetNext(&step, &bins);
        state.settings.scopeStep = step;
        state.settings.scopeBins = bins;
        changeGeometry(view, sync_rtx);
    } else if (msg.keys & KEY_HASH) {
        if (view->hasSweep)
            toggleListen(view, sync_rtx);
    } else if (msg.keys & KEY_STAR) {
        memset(view->peak, SCOPE_NO_LEVEL, sizeof(view->peak));
        memset(&view->ignore, 0, sizeof(view->ignore));
    } else if (msg.keys & (KEY_1 | KEY_3)) {
        uint8_t step = state.settings.scopeStep;
        changeSetting(view, &step, scope_stepCount(),
                      (msg.keys & KEY_1) ? -1 : 1, sync_rtx);
        state.settings.scopeStep = step;
    } else if (msg.keys & (KEY_4 | KEY_6)) {
        uint8_t bins = state.settings.scopeBins;
        changeSetting(view, &bins, scope_binCountCount(),
                      (msg.keys & KEY_4) ? -1 : 1, sync_rtx);
        state.settings.scopeBins = bins;
    } else if (msg.keys & KEY_7) {
        state.settings.scopeWaterfall = !state.settings.scopeWaterfall;
    }
}

/*
 * Open the scope for the host link, or re-centre it if it is open.
 */
static void hostStart(ui_state_t *ui_state, const freq_t center, bool *sync_rtx)
{
    if (state.scopeActive) {
        state.scopeCenter = center;
        changeGeometry(ui_state->scope, sync_rtx);
        return;
    }

    if ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
        ui_state->last_main_state = state.ui_screen;

    if (_ui_scopeEnter(ui_state, center, sync_rtx) == 0)
        state.ui_screen = BAND_SCOPE;
}

void _ui_scopeHost(ui_state_t *ui_state, const uint8_t request,
                   const freq_t freq, bool *sync_rtx)
{
    if (request == HOST_REQUEST_SCOPE_START) {
        hostStart(ui_state, freq, sync_rtx);
        return;
    }

    if (!state.scopeActive)
        return;

    switch (request) {
        case HOST_REQUEST_SCOPE_STOP:
            _ui_scopeExit(ui_state, sync_rtx);
            state.ui_screen = ui_state->last_main_state;
            break;
        case HOST_REQUEST_SCOPE_CONFIG:
            changeGeometry(ui_state->scope, sync_rtx);
            break;
        case HOST_REQUEST_SCOPE_LISTEN:
            ui_state->scope->captured = false;
            state.scopeListen = (freq != 0);
            state.scopeFreq = state.scopeListen ? freq : state.scopeCenter;
            *sync_rtx = true;
            break;
        default:
            break;
    }
}

void _ui_scopeStatus(ui_state_t *ui_state, bool *sync_rtx)
{
    struct scopeView *view = ui_state->scope;

    // PTT leaves the scope for the main screen, which transmits as usual
    if (platform_getPttStatus()) {
        _ui_scopeExit(ui_state, sync_rtx);
        state.ui_screen = ui_state->last_main_state;
        state.txDisable = false;
        return;
    }

    if (state.scopeListen) {
        if (view->captured)
            followCapture(view, sync_rtx);
        return;
    }

    const uint32_t lastSeq = view->sweep.seq;
    if (rtx_getScopeSweep(&view->sweep) != 0) {
        view->hasSweep = false;
        return;
    }
    if (view->hasSweep && (view->sweep.seq == lastSeq))
        return;
    if (!sameGeometry(&view->sweep)) {
        view->hasSweep = false;
        return;
    }

    const uint8_t bins = view->sweep.bins;
    view->hasSweep = true;
    scope_updatePeaks(view->peak, view->sweep.level, bins,
                      scope_decayDb(state.settings.scopeDecay));

    view->head = (view->head + 1) % WATERFALL_ROWS;
    memcpy(view->rows[view->head], view->sweep.level, bins);
    if (view->rowCount < WATERFALL_ROWS)
        view->rowCount++;

    if (!view->manualMarker || (view->marker >= bins)) {
        const int strongest = scope_strongest(view->sweep.level, bins);
        view->manualMarker = false;
        view->marker = (strongest < 0) ? (bins / 2) : (uint8_t)strongest;
    }

    captureSignal(view, sync_rtx);
}

/*
 * Waterfall colour of a level: black, blue, cyan, then yellow at the top.
 */
static color_t shade(const int8_t level)
{
    color_t color = { 0, 0, 0, 255 };

    if (level == SCOPE_NO_LEVEL)
        return theme_color(THEME_GRID);

    const uint16_t t = scope_barHeight(
        level, scope_topDbm(last_state.settings.scopeRange), SHADE_STEPS);
    if (t < 255) {
        color.b = (uint8_t)t;
    } else if (t < 510) {
        color.g = (uint8_t)(t - 255);
        color.b = 255;
    } else {
        color.r = (uint8_t)(t - 510);
        color.g = 255;
        color.b = (uint8_t)(255 - (t - 510));
    }

    return color;
}

/*
 * Horizontal geometry: the widest whole number of pixels per bin.
 */
static void plotWidth(const uint8_t bins, uint16_t *px, int16_t *x0)
{
    *px = CONFIG_SCREEN_WIDTH / bins;
    if (*px == 0)
        *px = 1;
    *x0 = (int16_t)((CONFIG_SCREEN_WIDTH - (*px * bins)) / 2);
}

static void drawBars(const struct scopeView *view, const int16_t top,
                     const uint16_t height)
{
    const struct scopeSweep *sweep = &view->sweep;
    const int8_t full = scope_topDbm(last_state.settings.scopeRange);
    const int16_t bottom = top + height;
    uint16_t px;
    int16_t x0;

    plotWidth(sweep->bins, &px, &x0);

    for (uint8_t i = 0; i < sweep->bins; i++) {
        const int16_t x = x0 + (int16_t)(i * px);
        const int8_t level = sweep->level[i];

        if (level == SCOPE_NO_LEVEL) {
            point_t pos = { x, top };
            gfx_drawRect(pos, px, height, theme_color(THEME_GRID), true);
            continue;
        }

        const uint16_t bar = scope_barHeight(level, full, height);
        if (bar > 0) {
            point_t pos = { x, (int16_t)(bottom - bar) };
            gfx_drawRect(pos, px, bar, theme_color(THEME_BAR), true);
        }

        if (last_state.settings.scopePeaksOff)
            continue;

        const uint16_t peak = scope_barHeight(view->peak[i], full, height);
        if (peak > 0) {
            point_t pos = { x, (int16_t)(bottom - peak) };
            gfx_drawRect(pos, px, 1, theme_color(THEME_ACCENT), true);
        }
    }

    const int16_t mx = x0 + (int16_t)(view->marker * px) + (int16_t)(px / 2);
    const point_t start = { mx, top };
    const point_t end = { mx, (int16_t)(bottom - 1) };
    gfx_drawLine(start, end, theme_color(THEME_WARNING));
}

static void drawWaterfall(const struct scopeView *view, const int16_t top)
{
    uint16_t px;
    int16_t x0;

    plotWidth(view->sweep.bins, &px, &x0);

    // Newest sweep on top
    for (uint8_t r = 0; r < view->rowCount; r++) {
        const uint8_t row = (view->head + WATERFALL_ROWS - r) % WATERFALL_ROWS;

        for (uint8_t i = 0; i < view->sweep.bins; i++) {
            point_t pos = { (int16_t)(x0 + i * px), (int16_t)(top + r) };
            gfx_drawRect(pos, px, 1, shade(view->rows[row][i]), true);
        }
    }
}

static void drawTopBar(void)
{
    char text[TEXT_SIZE];
    const freq_t center = last_state.scopeCenter;
    const uint32_t span = scope_stepHz(last_state.settings.scopeStep)
                        * scope_binCount(last_state.settings.scopeBins);

    if (last_state.scopeListen) {
        snprintf(text, sizeof(text), "Listen %s",
                 rtx_rxSquelchOpen() ? "open" : "closed");
    } else if (converter_active(&last_state.settings)) {
        converter_label(text, sizeof(text), &last_state.settings, center);
    } else {
        snprintf(text, sizeof(text), "%lu.%04lu %lukHz",
                 (unsigned long)(center / HZ_PER_MHZ),
                 (unsigned long)((center % HZ_PER_MHZ) / 100),
                 (unsigned long)(span / HZ_PER_KHZ));
    }

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), text);
}

static void drawMarkerLine(const struct scopeView *view)
{
    char text[TEXT_SIZE];
    const freq_t freq = markerFreq(view);
    const int8_t level = view->sweep.level[view->marker];

    converter_label(text, sizeof(text), &last_state.settings, freq);
    const size_t used = strlen(text);
    if (level == SCOPE_NO_LEVEL)
        snprintf(text + used, sizeof(text) - used, "  --");
    else
        snprintf(text + used, sizeof(text) - used, " %ddBm", level);

    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              view->manualMarker ? theme_color(THEME_TEXT) :
                                   theme_color(THEME_ACCENT),
              text);
}

void _ui_drawScope(const ui_state_t *ui_state)
{
    const struct scopeView *view = ui_state->scope;

    gfx_clearScreen();
    drawTopBar();

    if (!view->hasSweep) {
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Sweeping...");
        return;
    }

    const int16_t top = (int16_t)(layout.top_h + PLOT_TOP_GAP);
    const int16_t bottom = (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h);
    uint16_t barHeight = (uint16_t)(bottom - top);

    if (last_state.settings.scopeWaterfall) {
        barHeight -= WATERFALL_ROWS + WATERFALL_GAP;
        drawWaterfall(view, (int16_t)(top + barHeight + WATERFALL_GAP));
    }

    drawBars(view, top, barHeight);
    drawMarkerLine(view);
}

#endif // CONFIG_BAND_SCOPE

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_rows.h"
#include "core/memory_profiling.h"
#include "core/scope.h"
#include "core/state.h"
#include "rtx/rtx.h"

#include <stdlib.h>
#include <string.h>

#define SAMPLES 120    ///< Kept,
#define SAMPLE_MS 2000 ///< one in this time.
#define PER_ROW 20     ///< Points of a line in a row of the page.
#define HEIGHT 80U     ///< Of a graph: one for each dB.
#define TOP_DBM (-47)  ///< At its top; the bottom is SCOPE_FLOOR_DBM.
#define HEAP_MIN 8192U ///< Left free for the rest of the radio.

/// Rows of the page.
enum signalRow {
    SIGNAL_NOW = 0,
    SIGNAL_START,
    SIGNAL_LINE,
    SIGNAL_END = SIGNAL_LINE + (SAMPLES / PER_ROW),
    SIGNAL_SCOPE,
    SIGNAL_SCOPE_LINE,
};

/**
 * The last levels, on the heap while the page is allowed.
 */
struct signalLog {
    uint32_t count; ///< Taken since the start.
    uint32_t taken; ///< When the last one was, tick in ms.
    int8_t level[SAMPLES];
};

static struct signalLog *history;

void httpSignal_close(void)
{
    free(history);
    history = NULL;
}

void httpSignal_run(const uint32_t now)
{
    if (httpPages_allowed(NET_PAGE_SIGNAL) == false) {
        httpSignal_close();
        return;
    }
    if (history == NULL) {
        if ((getHeapSize() != 0) && (getCurrentFreeHeap() < HEAP_MIN))
            return;
        history = (struct signalLog *)calloc(1, sizeof(*history));
        if (history == NULL)
            return;
        history->taken = now - SAMPLE_MS;
    }
    if ((now - history->taken) < SAMPLE_MS)
        return;

    const int level = rtx_getRssi();
    history->taken = now;
    history->level[history->count % SAMPLES] = (level < SCOPE_FLOOR_DBM) ?
                                                   SCOPE_FLOOR_DBM :
                                               (level > INT8_MAX) ? INT8_MAX :
                                                                    level;
    history->count++;
}

static void startGraph(struct httpText *t, const unsigned width)
{
    http_printf(t,
                "<svg viewBox=\"0 0 %u %u\" width=\"%u\" stroke=\"#28c\" "
                "fill=\"none\"><path stroke=\"#888\" d=\"M0 0H%uM0 40H%uM0 "
                "80H%u\"/><polyline points=\"",
                width, HEIGHT, 2 * width, width, width, width);
}

/*
 * All as long as each other: a row that is sent in parts is made again with
 * other levels.
 */
static void putPoint(struct httpText *t, const unsigned x, const int8_t level)
{
    http_printf(t, "%03u,%02u ", x,
                HEIGHT - scope_barHeight(level, TOP_DBM, HEIGHT));
}

/*
 * A part of the line of the last minutes. number: levels taken when the
 * page began.
 */
static void putLevels(const struct httpPage *page, const uint32_t row,
                      struct httpText *t)
{
    for (uint32_t x = row * PER_ROW; x < ((row + 1) * PER_ROW); x++) {
        const uint32_t back = SAMPLES - x;
        const uint32_t at = page->number - back;
        // Not before the first, and not those that are overwritten
        if ((history != NULL) && (back <= page->number)
            && ((history->count - at) <= SAMPLES))
            putPoint(t, 2 * x, history->level[at % SAMPLES]);
    }
}

static bool scopeRow(const uint32_t index, struct httpText *t)
{
#ifdef CONFIG_SCOPE
    struct scopeSweep sweep;

    if (rtx_getScopeSweep(&sweep) < 0)
        return false;

    if (index == SIGNAL_SCOPE) {
        http_put(t, "<p>Band scope, ");
        httpRow_frequency(t, scope_binFreq(&sweep, 0));
        http_put(t, " to ");
        httpRow_frequency(t, scope_binFreq(&sweep, sweep.bins - 1));
        http_put(t, " MHz<br>");
        startGraph(t, SCOPE_BINS_MAX);
        return true;
    }

    const uint32_t first = (index - SIGNAL_SCOPE_LINE) * PER_ROW;
    if (first >= sweep.bins) {
        http_put(t, "\"/></svg>");
        return false;
    }
    for (uint32_t i = first; (i < (first + PER_ROW)) && (i < sweep.bins); i++)
        putPoint(t, i * SCOPE_BINS_MAX / sweep.bins, sweep.level[i]);
    return true;
#else
    (void)index;
    (void)t;
    return false;
#endif
}

bool httpSignal_row(struct httpPage *page, const uint32_t index,
                    struct httpText *t)
{
    if (index >= SIGNAL_SCOPE)
        return scopeRow(index, t);

    if (index == SIGNAL_NOW) {
        page->number = (history != NULL) ? history->count : 0;
        http_put(t, "<p><b>");
        httpRow_frequency(t, state.channel.rx_frequency);
        http_printf(t,
                    "</b> MHz, %d dBm<p>The last %u minutes, from %d to %d "
                    "dBm<br>",
                    (int)rtx_getRssi(), SAMPLES * SAMPLE_MS / 60000,
                    SCOPE_FLOOR_DBM, TOP_DBM);
    } else if (index == SIGNAL_START) {
        startGraph(t, 2 * SAMPLES);
    } else if (index < SIGNAL_END) {
        putLevels(page, index - SIGNAL_LINE, t);
    } else {
        http_put(t, "\"/></svg>");
    }

    return true;
}

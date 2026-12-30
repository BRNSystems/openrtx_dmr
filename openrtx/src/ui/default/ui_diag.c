/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_TOOLS

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/graphics.h"
#include "core/memory_profiling.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "ui/ui_default.h"
#ifdef CONFIG_FLASH_FS
#include "core/fs.h"
#endif

#define ROWS_MAX 28U    ///< Rows of the page.
#define NAME_MAX_LEN 28 ///< Left text, with NUL: a line of a crash.
#define VALUE_MAX_LEN 16
#define THREADS_MAX 12U
#define REPORT_MAX 256U ///< Crash report read.
#define MS_PER_MIN 60000U
#define KB 1024U

struct diagRow {
    char name[NAME_MAX_LEN];
    char value[VALUE_MAX_LEN];
};

/**
 * What the page shows, taken when it opens and at each Enter.
 */
struct diag {
    struct diagRow row[ROWS_MAX];
    struct threadStack thread[THREADS_MAX];
    char report[REPORT_MAX];
    uint8_t count; ///< Rows used.
    uint8_t first; ///< Row at the top.
};

static struct diag *dg;

static void add(const char *name, const char *fmt, ...)
{
    if (dg->count >= ROWS_MAX)
        return;

    struct diagRow *row = &dg->row[dg->count++];
    va_list args;

    snprintf(row->name, sizeof(row->name), "%s", name);
    va_start(args, fmt);
    vsnprintf(row->value, sizeof(row->value), fmt, args);
    va_end(args);
}

static void addTime(void)
{
    const unsigned long min = (unsigned long)(getTick() / MS_PER_MIN);

    add("Running", "%luh %02lum", min / 60U, min % 60U);
}

static void addMemory(void)
{
    add("Heap free", "%u B", getCurrentFreeHeap());
    add("Lowest", "%u B", getAbsoluteFreeHeap());
    add("Heap size", "%u B", getHeapSize());

#ifdef CONFIG_FLASH_FS
    struct fsUsage usage;
    if (fs_usage(&usage) == 0)
        add("Files", "%lu/%lu KB",
            (unsigned long)(usage.blocksUsed * (usage.blockSize / KB)),
            (unsigned long)(usage.blockCount * (usage.blockSize / KB)));
#endif
}

/*
 * The cause of the last reset, and the text of the last crash.
 */
static void addCrash(void)
{
#ifdef CONFIG_CRASH_LOG
    const size_t len = platform_crashReport(dg->report,
                                            sizeof(dg->report) - 1U);
    char *save = NULL;

    dg->report[len] = '\0';
    char *line = strtok_r(dg->report, "\r\n", &save);
    while (line != NULL) {
        add(line, "%s", "");
        line = strtok_r(NULL, "\r\n", &save);
    }
#endif
}

static void addStacks(void)
{
    const size_t count = memprof_threadStacks(dg->thread, THREADS_MAX);

    if (count > 0)
        add("Stacks", "free of size");
    for (size_t i = 0; i < count; i++)
        add(dg->thread[i].name, "%lu/%lu", (unsigned long)dg->thread[i].minFree,
            (unsigned long)dg->thread[i].size);
}

static void take(void)
{
    dg->count = 0;
    addTime();
    addMemory();
    addCrash();
    addStacks();
}

int _ui_diagEnter(void)
{
    dg = calloc(1, sizeof(*dg));
    if (dg == NULL)
        return -ENOMEM;

    take();
    return 0;
}

void _ui_diagExit(void)
{
    free(dg);
    dg = NULL;
}

bool _ui_diagKey(const kbd_msg_t msg)
{
    const uint8_t rows = _ui_menuRows();

    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & KEY_ENTER)
        take();
    else if ((msg.keys & (KEY_UP | KNOB_LEFT)) && (dg->first > 0))
        dg->first--;
    else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT))
             && ((dg->first + rows) < dg->count))
        dg->first++;

    return true;
}

void _ui_drawDiag(void)
{
    const uint8_t rows = _ui_menuRows();
    point_t pos = layout.line1_pos;

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Diagnostics");
    for (uint8_t i = dg->first; (i < dg->count) && (i < (dg->first + rows));
         i++) {
        _ui_toolsRow(pos, false, dg->row[i].name, dg->row[i].value);
        pos.y += layout.menu_h;
    }
}

#endif // CONFIG_TOOLS

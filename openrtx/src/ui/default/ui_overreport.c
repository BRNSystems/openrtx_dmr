/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_OVER_REPORT

#include "core/eventlog.h"
#include "core/graphics.h"
#include "core/over_report.h"
#include "core/script_cmd.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "rtx/overlog.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * The report of each over on the main screen, and Tools > More tools > Over
 * reports, docs/specs/over-report.md.
 */

#define RECORDS_MAX 4U ///< Of the event log, looked at in one go.
#define LIST_MAX 24U   ///< Overs in the list.
#define READ_AT_ONCE 8U
#define READ_MAX 128U  ///< Records looked through for them.

/**
 * The tool, on the heap while it is open.
 */
struct reportTool {
    struct eventRecord over[LIST_MAX]; ///< Newest first.
    uint32_t appended;                 ///< Records of the log at that time.
    uint8_t count;
    uint8_t selected;
    bool detail; ///< One over is shown.
};

static struct reportTool *tool;
static struct eventRecord last; ///< The over reported.
static long long shownFrom;     ///< Tick, ms.
static uint32_t logSeen;        ///< Records of the event log seen.
static bool shown;              ///< The line is on the main screen.

/*
 * The newest reception among the records since the last look.
 */
static bool newOver(void)
{
    struct eventRecord recs[RECORDS_MAX];
    const uint32_t appended = eventlog_appended();
    const uint32_t behind = appended - logSeen;

    if (behind == 0)
        return false;

    logSeen = appended;
    const size_t count =
        eventlog_read(0, recs, (behind < RECORDS_MAX) ? behind : RECORDS_MAX);
    const struct eventRecord *over = overReport_newest(recs, count);
    if (over == NULL)
        return false;

    last = *over;
    return true;
}

bool _ui_overReportTick(void)
{
    const uint8_t choice = state.settings.overReport;

    if (choice == OVER_REPORT_OFF) {
        const bool was = shown;
        logSeen = eventlog_appended();
        shown = false;
        return was;
    }

    if (newOver()) {
        shown = true;
        shownFrom = getTick();
        return true;
    }
    if (!shown)
        return false;

    const uint32_t time = overReport_shownMs(choice);
    if (rtx_isTransmitting()
        || ((time != 0) && ((getTick() - shownFrom) >= time))) {
        shown = false;
        return true;
    }

    return false;
}

bool _ui_overReportLine(char *buf, const size_t size)
{
    if (shown)
        overReport_line(buf, size, &last);

    return shown;
}

/*
 * The newest receptions, a few records at a time: a read is from the flash.
 */
static void readList(void)
{
    struct eventRecord recs[READ_AT_ONCE];
    size_t count = READ_AT_ONCE;

    tool->appended = eventlog_appended();
    tool->count = 0;
    for (size_t from = 0; (from < READ_MAX) && (count == READ_AT_ONCE);
         from += READ_AT_ONCE) {
        count = eventlog_read(from, recs, READ_AT_ONCE);
        for (size_t i = 0; i < count; i++) {
            if ((recs[i].kind == EVENT_RX) && (tool->count < LIST_MAX))
                tool->over[tool->count++] = recs[i];
        }
        if (tool->count == LIST_MAX)
            break;
    }
}

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    readList();
    return 0;
}

static void leave(void)
{
    free(tool);
    tool = NULL;
}

/*
 * A new over comes to the top of the list, not while one is looked at.
 */
static bool tick(void)
{
    if (tool->detail || (tool->appended == eventlog_appended()))
        return false;

    readList();
    if (tool->selected >= tool->count)
        tool->selected = 0;
    return true;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC) {
        if (!tool->detail)
            return false;
        tool->detail = false;
        return true;
    }
    if (tool->count == 0)
        return true;

    tool->selected = _ui_fieldMove(tool->selected, tool->count, msg);
    if (msg.keys & KEY_ENTER)
        tool->detail = !tool->detail;
    return true;
}

static void overTime(char *buf, const size_t size,
                     const struct eventRecord *rec)
{
    const uint32_t time = eventlog_seconds(rec->time);

    if (time == 0)
        snprintf(buf, size, "--:--");
    else
        _ui_fieldTime(buf, size, time);
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    const struct eventRecord *rec = &tool->over[index];
    const int average = overlog_average(rec);
    char time[8];
    char length[OVER_REPORT_LENGTH_SIZE];

    overTime(time, sizeof(time), rec);
    overReport_length(length, sizeof(length), rec->duration);
    snprintf(left, size, "%s  %s", time, length);
    snprintf(right, size, "%d", (average != 0) ? average : rec->level);
}

static void drawDetail(void)
{
    const struct eventRecord *rec = &tool->over[tool->selected];
    const uint32_t freq = rec->frequency & ~EVENTLOG_CONVERTER;
    const int average = overlog_average(rec);
    char time[8];
    char length[OVER_REPORT_LENGTH_SIZE];
    char text[96];

    overTime(time, sizeof(time), rec);
    overReport_length(length, sizeof(length), rec->duration);
    if (rec->src[0] == '\0')
        snprintf(text, sizeof(text), "%s", time);
    else
        snprintf(text, sizeof(text), "%s  %.*s", time, EVENTLOG_PARTY_LEN,
                 rec->src);
    _ui_fieldTitle(text);

    int used = snprintf(text, sizeof(text), "%lu.%05lu %s\nLength %s\n",
                        (unsigned long)(freq / 1000000U),
                        (unsigned long)((freq % 1000000U) / 10U),
                        scriptCmd_modeName(rec->mode), length);
    if (average == 0)
        snprintf(&text[used], sizeof(text) - used, "Strongest %d dBm",
                 rec->level);
    else
        snprintf(&text[used], sizeof(text) - used,
                 "Average %d dBm\nStrongest %d (+%d)", average, rec->level,
                 rec->level - average);
    _ui_fieldText(text);
}

static void draw(void)
{
    if (tool->count == 0)
        _ui_fieldMessage(ui_overReportTool.name, state.settings.event_log ?
                                                     "Nobody heard yet" :
                                                     "The event log is off");
    else if (tool->detail)
        drawDetail();
    else
        _ui_fieldList("Over reports, dBm", tool->count, tool->selected, row);
}

const struct fieldTool ui_overReportTool = {
    .name = "Over reports",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_OVER_REPORT

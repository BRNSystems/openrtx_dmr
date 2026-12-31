/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_MISSED_CALLS

#include "core/graphics.h"
#include "core/missed_calls.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/userdb.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Missed calls, docs/specs/missed-calls.md, and the
 * watch over the event log behind it.
 */

#define RECORDS_MAX 4U      ///< Of the event log, looked at in one go.
#define MARK_PERIOD_S 4     ///< The mark takes turns with the clock.
#define MARK_SHOWN_S 2      ///< Of these, the mark.
#define UNITS_PER_SECOND 10 ///< Of a duration.
#define TEXT_SIZE 32

/**
 * The watch, on the heap from boot on.
 */
struct missedWatch {
    struct missedTracker tracker;
    struct missedCall lost;        ///< Not answered, waits to be written.
    char recording[REC_NAME_SIZE]; ///< Automatic recording last made.
    uint32_t appended;             ///< Records of the event log seen.
    uint32_t changes;              ///< recorder_changes() seen.
    uint8_t unseen;                ///< Calls not seen yet.
    bool hasLost;                  ///< lost is valid.
};

/**
 * The tool, on the heap while it is open.
 */
struct missedTool {
    struct missedList list;
    const char *note; ///< In place of the title until the next key.
    uint8_t selected;
    bool detail;      ///< One call is shown.
};

static struct missedWatch *watch;
static struct missedTool *tool;

int _ui_missedInit(void)
{
    struct missedList *list = malloc(sizeof(*list));

    watch = calloc(1, sizeof(*watch));
    if ((watch != NULL) && (list != NULL) && (missedCalls_load(list) == 0))
        watch->unseen = (uint8_t)missedCalls_unseen(list);

    free(list);
    return (watch == NULL) ? -ENOMEM : 0;
}

/*
 * Remember the name of an automatic recording while it is made.
 */
static void watchRecorder(void)
{
    const uint32_t changes = recorder_changes();
    struct recorderStatus status;

    if (changes == watch->changes)
        return;

    watch->changes = changes;
    recorder_getStatus(&status);
    if ((status.flags & RECORDER_FLAG_FILE_OPEN)
        && ((status.flags & (RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO)) == 0))
        memcpy(watch->recording, status.name, sizeof(watch->recording));
}

static void watchLog(void)
{
    const uint32_t appended = eventlog_appended();
    const uint32_t behind = appended - watch->appended;
    struct eventRecord recs[RECORDS_MAX];

    if (behind == 0)
        return;

    watch->appended = appended;
    const struct missedOwner owner = {
        .callsign = state.settings.callsign,
        .dmrId = state.settings.dmr_id,
    };
    size_t count = eventlog_read(0, recs,
                                 (behind < RECORDS_MAX) ? behind : RECORDS_MAX);
    while (count > 0) {
        count--;
        if (missedCalls_over(&watch->tracker, &recs[count], &owner, getTick(),
                             _ui_fieldClock(&state.time), watch->recording,
                             &watch->lost))
            watch->hasLost = true;
    }
}

bool _ui_missedTick(void)
{
    if (watch == NULL)
        return false;

    if (state.settings.recMissed == MISSED_OFF) {
        // What was logged meanwhile is not looked at later
        watch->appended = eventlog_appended();
        watch->tracker.pending = false;
        return false;
    }

    watchRecorder();
    watchLog();
    if (!watch->hasLost)
        watch->hasLost = missedCalls_due(&watch->tracker, getTick(),
                                         &watch->lost);

    // The flash waits for a quiet moment, and for the list to be closed
    if (!watch->hasLost || (tool != NULL) || rtx_isTransmitting())
        return false;

    const int unseen = missedCalls_add(&watch->lost);
    watch->hasLost = false;
    if (unseen >= 0)
        watch->unseen = (uint8_t)unseen;
    return true;
}

bool _ui_missedDrawTop(void)
{
    if ((watch == NULL) || (watch->unseen == 0)
        || ((last_state.time.second % MARK_PERIOD_S) >= MARK_SHOWN_S))
        return false;

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_WARNING), "%u missed", watch->unseen);
    return true;
}

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    if (missedCalls_load(&tool->list) < 0)
        tool->note = "Read failed";
    return 0;
}

/*
 * What was on the screen is seen, once it is left.
 */
static void leave(void)
{
    if (tool == NULL)
        return;

    if (missedCalls_unseen(&tool->list) > 0) {
        for (size_t i = 0; i < tool->list.count; i++)
            tool->list.call[i].seen = 1;
        missedCalls_save(&tool->list);
    }
    if (watch != NULL)
        watch->unseen = 0;

    free(tool);
    tool = NULL;
}

static void play(const struct missedCall *call)
{
    char path[REC_PATH_SIZE];
    struct recorderStatus status;

    recorder_getStatus(&status);
    if (status.state == RECORDER_PLAYING) {
        recorder_stop();
        return;
    }

    if (call->recording[0] == '\0') {
        tool->note = "Not recorded";
        return;
    }

    snprintf(path, sizeof(path), REC_DIR "/%s", call->recording);
    const int ret = recorder_play(path);
    if (ret == -ENOENT)
        tool->note = "File deleted";
    else if (ret == -ENOTSUP)
        tool->note = "Not in this mode";
    else if (ret < 0)
        tool->note = "Busy";
}

static void removeSelected(void)
{
    struct missedList *list = &tool->list;
    const size_t index = tool->selected;

    list->count--;
    memmove(&list->call[index], &list->call[index + 1U],
            (list->count - index) * sizeof(list->call[0]));
    if ((tool->selected >= list->count) && (tool->selected > 0))
        tool->selected--;
    if (missedCalls_save(list) < 0)
        tool->note = "Write failed";
    tool->detail = false;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys == 0)
        return true;

    tool->note = NULL;
    if (msg.keys & KEY_ESC) {
        const bool stay = tool->detail;
        if (stay)
            recorder_stop();
        tool->detail = false;
        return stay;
    }

    if (tool->list.count == 0)
        return true;

    tool->selected = _ui_fieldMove(tool->selected, tool->list.count, msg);
    if ((msg.keys & KEY_9) && tool->detail)
        removeSelected();
    else if ((msg.keys & KEY_ENTER) && tool->detail)
        play(&tool->list.call[tool->selected]);
    else if (msg.keys & KEY_ENTER)
        tool->detail = true;

    return true;
}

/*
 * The caller: the callsign of the user list for a DMR ID it holds.
 */
static void printCaller(char *buf, const size_t size,
                        const struct missedCall *call)
{
#ifdef CONFIG_USER_DB
    struct userdbEntry user;

    if (rtx_isDmrMode(call->mode)
        && (userdb_lookup((uint32_t)strtoul(call->from, NULL, 10), &user)
            == 0)) {
        snprintf(buf, size, "%s", user.callsign);
        return;
    }
#endif
    snprintf(buf, size, "%s", call->from);
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    const struct missedCall *call = &tool->list.call[index];

    printCaller(left, size, call);
    if (call->time == 0)
        snprintf(right, size, "--:--");
    else
        _ui_fieldTime(right, size, call->time);
    // An asterisk for those not seen before
    if (call->seen == 0)
        strncat(right, " *", size - strlen(right) - 1U);
}

static void drawLine(const uint8_t line, const char *text)
{
    point_t pos = layout.line1_pos;

    pos.y += (int16_t)(line * layout.menu_h);
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_LEFT,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", text);
}

static void drawDetail(void)
{
    const struct missedCall *call = &tool->list.call[tool->selected];
    struct recorderStatus status;
    char text[TEXT_SIZE];

    printCaller(text, sizeof(text), call);
    _ui_fieldTitle((tool->note != NULL) ? tool->note : text);

    snprintf(text, sizeof(text), "%s %s",
             (call->mode == OPMODE_M17) ? "M17" : "DMR", call->from);
    drawLine(0, text);

    if (call->time == 0) {
        drawLine(1, "Time not known");
    } else {
        const datetime_t local = utcToLocalTime(
            datetime_fromSeconds(call->time), last_state.settings.utc_timezone);
        snprintf(text, sizeof(text), "%02d.%02d. %02d:%02d:%02d", local.date,
                 local.month, local.hour, local.minute, local.second);
        drawLine(1, text);
    }

    snprintf(text, sizeof(text), "%u.%u s, %u over%s",
             call->duration / UNITS_PER_SECOND,
             call->duration % UNITS_PER_SECOND, call->overs,
             (call->overs == 1) ? "" : "s");
    drawLine(2, text);

    recorder_getStatus(&status);
    if (status.state == RECORDER_PLAYING)
        drawLine(4, "Ent stops");
    else if (call->recording[0] == '\0')
        drawLine(4, "Not recorded");
    else
        drawLine(4, "Ent plays it");
    drawLine(5, "9 deletes");
}

static void draw(void)
{
    const char *title = (tool->note != NULL) ? tool->note : ui_missedTool.name;

    if (tool->list.count == 0)
        _ui_fieldMessage(title, "None");
    else if (tool->detail)
        drawDetail();
    else
        _ui_fieldList(title, tool->list.count, tool->selected, row);
}

const struct fieldTool ui_missedTool = {
    .name = "Missed calls",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_MISSED_CALLS

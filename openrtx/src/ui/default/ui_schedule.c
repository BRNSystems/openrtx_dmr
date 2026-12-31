/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_EMCOM

#include "core/gateway.h"
#include "core/graphics.h"
#include "core/log.h"
#include "core/sat_track.h"
#include "core/schedule.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include "ui/ui_scan.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Tools > More tools > Schedules, and what they do in the background: the
 * reminder, and tuning there and back. docs/specs/emcom.md.
 */

#define QUIET_MS 5000 ///< Without a signal, before the radio is tuned.
#define MINUTE_S 60U
#define HOUR_MINUTES 60U
#define DAY_MINUTES 1440U
#define ALARM_HZ 880
#define ALARM_TICKS 20 ///< vp_tick() calls, 500 ms.
#define TEXT_SIZE 32U
#define NOTICE_SIZE 80U

/**
 * What is going on, on the heap while there is something.
 */
struct scheduleRun {
    long long busyAt;           ///< Tick at which something was heard or sent.
    const char *text;           ///< Of the notice, NULL: that of remind.
    uint32_t noticeEnd;         ///< Local time.
    struct scheduleSlot remind; ///< Told by the notice.
    struct scheduleSlot slot;   ///< To tune to.
    channel_t home;             ///< Where the radio was.
    channel_t there;            ///< Where it was tuned to.
    bool noticeUp;
    bool beepDue;
    bool active;   ///< slot is waited for, or tuned to.
    bool scan;     ///< A scan was stopped, or has to wait.
    bool scanDark; ///< That scan belongs to the standby.
};

/**
 * The tool, on the heap while it is open.
 */
struct scheduleTool {
    struct scheduleList list;
    const char *message; ///< Instead of the list, NULL for none.
    const char *note;    ///< In place of the title until the next key.
    uint8_t selected;
    bool detail;         ///< One slot is shown.
};

static struct scheduleRun *run;
static struct scheduleTool *tool;
static uint32_t remindedStart; ///< Start of the slot last told, local time.
static uint32_t tunedStart;    ///< Of the one last taken to tune to.
static uint32_t lastMinute;    ///< In which the file was read.

/*
 * The time the radio shows, seconds since 2000, 0 if it was never set.
 */
static uint32_t localNow(void)
{
    if (_ui_fieldClock(&state.time) == 0)
        return 0;

    const datetime_t local = utcToLocalTime(state.time,
                                            state.settings.utc_timezone);
    return datetime_toSeconds(&local);
}

static uint32_t endOf(const struct scheduleSlot *slot)
{
    return slot->start + (slot->entry.minutes * MINUTE_S);
}

static bool onMainScreen(void)
{
    return (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
}

static bool isBusy(void)
{
    return rtx_isTransmitting() || platform_getPttStatus()
        || rtx_rxSquelchOpen() || rtx_rxActivity();
}

static void showNotice(const char *text, const uint32_t end)
{
    run->text = text;
    run->noticeEnd = end;
    run->noticeUp = true;
}

/*
 * Read the file for slots that began. Returns true with a new notice.
 */
static bool look(const uint32_t now)
{
    const settings_t *s = &state.settings;
    bool notice = false;

    if (run == NULL) {
        run = calloc(1, sizeof(*run));
        if (run == NULL)
            return false;
        run->busyAt = getTick();
    }

    // The clock was set back: what follows now counts again
    if (remindedStart > now)
        remindedStart = now;
    if (tunedStart > now)
        tunedStart = now;

    if ((s->scheduleAlert != SCHEDULE_ALERT_OFF)
        && (schedule_look(now, remindedStart, &run->remind) > 0)) {
        remindedStart = run->remind.start;
        run->beepDue = (s->scheduleAlert == SCHEDULE_ALERT_BEEP);
        showNotice(NULL, endOf(&run->remind));
        notice = true;
    }

    // Those with a note alone are passed over
    while (s->scheduleTune && !run->active
           && (schedule_look(now, tunedStart, &run->slot) > 0)) {
        tunedStart = run->slot.start;
        run->active = (run->slot.entry.where[0] != '\0');
    }

    return notice;
}

/*
 * Put the channel back.
 */
static void goHome(void)
{
    state.channel = run->home;
    state.scheduleAway = false;
    run->active = false;
}

static void resumeScan(bool *sync_rtx)
{
    // The scan of the standby ended with it
    if (run->scan && (!run->scanDark || state.standby))
        ui_scanHostRequest((state.ui_screen == MAIN_MEM) ?
                               SCAN_REQUEST_START_MEM :
                               SCAN_REQUEST_START_VFO,
                           sync_rtx);
    run->scan = false;
}

static void goThere(bool *sync_rtx)
{
    const char *where = run->slot.entry.where;
    int32_t position;
    const int ret = tuneTarget_find(where, state.channel.power, &run->there,
                                    &position);

    if ((ret < 0) || !_ui_freq_check_limits(run->there.rx_frequency)) {
        log_write(LOG_LEVEL_WARN, "schedule", "cannot tune to %s (%d)", where,
                  ret);
        showNotice("Schedule: no such channel", endOf(&run->slot));
        run->active = false;
        return;
    }

    if (ui_scanRunning()) {
        run->scan = true;
        run->scanDark = state.standby;
        ui_scanHostRequest(SCAN_REQUEST_STOP, sync_rtx);
    }

    // The channel mode shows the name
    if (run->there.name[0] == '\0')
        strncpy(run->there.name, where, sizeof(run->there.name) - 1U);
    run->home = state.channel;
    state.channel = run->there;
    state.scheduleAway = true;
    *sync_rtx = true;
    log_write(LOG_LEVEL_INFO, "schedule", "tuned to %s", where);
}

/*
 * A message its mode has not begun with: the UI goes back to another mode
 * after it. Not inlined: the copy of the status is large.
 */
static bool __attribute__((noinline)) messageWaits(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    return (state.smsTxRequest != SMS_TX_REQUEST_NONE)
        || (status.smsTxRequest != SMS_TX_REQUEST_NONE);
}

/*
 * Whether the radio may be tuned now: nothing is going on.
 */
static bool isFree(const bool editing)
{
    if (editing || !onMainScreen() || ((getTick() - run->busyAt) < QUIET_MS)
        || messageWaits())
        return false;
#ifdef CONFIG_PARROT
    if (gateway_isAway())
        return false;
#endif
#ifdef CONFIG_SATELLITES
    if (satTrack_running())
        return false;
#endif
#ifdef CONFIG_DMR_ROAM
    if (ui_roaming())
        return false;
#endif
#ifdef CONFIG_DUAL_WATCH
    if (state.dualAway)
        return false;
#endif
    return true;
}

static void followSlot(const uint32_t now, const bool editing, bool *sync_rtx)
{
    const bool over = (now >= endOf(&run->slot)) || (now < run->slot.start)
                   || (state.settings.scheduleTune == 0);

    if (!state.scheduleAway) {
        if (over)
            run->active = false;
        else if (isFree(editing))
            goThere(sync_rtx);
        return;
    }

    // Somebody else tuned the radio: it stays there. The macro menu may
    // change the mode, without a wish to stay
    if (state.channel.rx_frequency != run->there.rx_frequency) {
        state.scheduleAway = false;
        run->active = false;
        *sync_rtx = true;
        return;
    }

    if (over && isFree(editing)) {
        goHome();
        *sync_rtx = true;
        resumeScan(sync_rtx);
    } else if (platform_getPttStatus()
               && (!run->noticeUp || (run->text == NULL))) {
        showNotice("Listening only. Enter stays here, Esc goes back",
                   now + MINUTE_S);
    }
}

bool _ui_scheduleTick(const bool editing, bool *wake, bool *sync_rtx)
{
    const uint32_t now = localNow();
    const bool wasUp = (run != NULL) && run->noticeUp;
    const bool wasAway = state.scheduleAway;
    const bool wanted = state.settings.scheduleTune
                     || (state.settings.scheduleAlert != SCHEDULE_ALERT_OFF);

    *wake = false;
    // The flash waits for the end of a transmission
    if (wanted && (now != 0) && ((now / MINUTE_S) != lastMinute)
        && !rtx_isTransmitting()) {
        lastMinute = now / MINUTE_S;
        *wake = look(now);
    }

    if (run == NULL)
        return false;

    if (isBusy())
        run->busyAt = getTick();
    else if (run->beepDue && run->noticeUp && !state.standby) {
        vp_tone(ALARM_HZ, ALARM_TICKS);
        run->beepDue = false;
    }

    if (run->active)
        followSlot(now, editing, sync_rtx);
    if (run->noticeUp && (now >= run->noticeEnd))
        run->noticeUp = false;

    const bool changed = *wake || (run->noticeUp != wasUp)
                      || (state.scheduleAway != wasAway);
    if (!run->noticeUp && !run->active) {
        free(run);
        run = NULL;
    }

    return changed;
}

bool _ui_scheduleKey(const kbd_msg_t msg, const bool locked, bool *sync_rtx)
{
    char where[TUNE_TARGET_SIZE];

    // Not tuned away from somebody who uses the keys
    if ((run != NULL) && (msg.keys != 0))
        run->busyAt = getTick();

    // The macro menu is for the channel heard now
    if ((run == NULL) || (msg.keys == 0) || (msg.keys & KEY_MONI))
        return false;

    run->noticeUp = false;
    if (!state.scheduleAway || locked)
        return false;

    goHome();
    *sync_rtx = true;
    // A menu opened by the PC: what it changes is the user's channel
    if (!onMainScreen())
        return false;

    if (msg.keys & KEY_ENTER) {
        run->scan = false;
        memcpy(where, run->slot.entry.where, sizeof(where));
        _ui_tuneTarget(where, sync_rtx);
        return true;
    }

    // Any other key does what it always does, but on the channel in use
    if ((msg.keys & KEY_ESC) == 0)
        return false;

    resumeScan(sync_rtx);
    return true;
}

bool _ui_scheduleDeferScan(void)
{
    if (!state.scheduleAway)
        return false;

    run->scan = true;
    run->scanDark = true;
    return true;
}

channel_t *_ui_scheduleHome(void)
{
    return state.scheduleAway ? &run->home : NULL;
}

void _ui_scheduleSkip(void)
{
    if ((run != NULL) && !state.scheduleAway)
        run->active = false;
}

void ui_scheduleEnd(void)
{
    if (!state.scheduleAway)
        return;

    goHome();
    ui_pushEvent(EVENT_HOST, 0);
}

static void printMinute(char *buf, const size_t size, const uint32_t minute)
{
    snprintf(buf, size, "%02lu:%02lu",
             (unsigned long)((minute % DAY_MINUTES) / HOUR_MINUTES),
             (unsigned long)(minute % HOUR_MINUTES));
}

bool _ui_scheduleDrawTop(void)
{
    char time[TEXT_SIZE];

    if (!state.scheduleAway || (run == NULL))
        return false;

    printMinute(time, sizeof(time), endOf(&run->slot) / MINUTE_S);
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_WARNING), "until %s", time);
    return true;
}

static const char *entryText(const struct scheduleEntry *entry)
{
    return (entry->note[0] != '\0') ? entry->note : entry->where;
}

void _ui_drawScheduleNotice(void)
{
    char text[NOTICE_SIZE];
    char time[TEXT_SIZE];

    if ((run == NULL) || !run->noticeUp)
        return;

    if (run->text != NULL) {
        _ui_drawNoticeBox(run->text);
        return;
    }

    printMinute(time, sizeof(time), run->remind.entry.start);
    snprintf(text, sizeof(text), "%s %s", time, entryText(&run->remind.entry));
    if (run->remind.others > 0) {
        const size_t used = strlen(text);
        snprintf(text + used, sizeof(text) - used, " (+%u)",
                 run->remind.others);
    }
    _ui_drawNoticeBox(text);
}

/*
 * The list
 */

static int enter(void)
{
    tool = calloc(1, sizeof(*tool));
    if (tool == NULL)
        return -ENOMEM;

    const int ret = schedule_load(&tool->list);
    if (ret == -ENOENT)
        tool->message = "No " SCHEDULE_FILE;
    else if (ret < 0)
        tool->message = "Read failed";
    else if (tool->list.count == 0)
        tool->message = "None in the file";
    else if (tool->list.skipped > 0)
        tool->note = "Bad line in the file";
    return 0;
}

static void leave(void)
{
    free(tool);
    tool = NULL;
}

static void tune(bool *home)
{
    const char *where = tool->list.entry[tool->selected].where;

    if (where[0] == '\0')
        tool->note = "No channel given";
    else if (_ui_tuneTarget(where, home) < 0)
        tool->note = "No such channel";
}

static bool key(const kbd_msg_t msg, bool *home)
{
    if (msg.keys == 0)
        return true;

    tool->note = NULL;
    if (msg.keys & KEY_ESC) {
        const bool stay = tool->detail;
        tool->detail = false;
        return stay;
    }
    if ((tool->message != NULL) || msg.long_press)
        return true;

    tool->selected = _ui_fieldMove(tool->selected, tool->list.count, msg);
    if ((msg.keys & KEY_ENTER) && tool->detail)
        tune(home);
    else if (msg.keys & KEY_ENTER)
        tool->detail = true;

    return true;
}

static void row(const size_t index, char *left, char *right, const size_t size)
{
    const struct scheduleEntry *entry = &tool->list.entry[index];

    snprintf(left, size, "%s", entryText(entry));
    printMinute(right, size, entry->start);
}

static void drawDetail(void)
{
    const struct scheduleEntry *entry = &tool->list.entry[tool->selected];
    char start[TEXT_SIZE];
    char end[TEXT_SIZE];
    char days[SCHEDULE_DAYS_SIZE];

    printMinute(start, sizeof(start), entry->start);
    printMinute(end, sizeof(end), (uint32_t)entry->start + entry->minutes);
    schedule_formatDays(days, entry->days);

    if (tool->note != NULL)
        _ui_fieldTitle(tool->note);
    else
        _ui_printFitted(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                        theme_color(THEME_TEXT), _ui_lineWidth(), "%s - %s",
                        start, end);
    _ui_printFitted(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_ACCENT), _ui_lineWidth(), "%s",
                    (entry->where[0] != '\0') ? entry->where : "Reminder only");
    _ui_fieldText(entry->note);
    _ui_fieldHint(days);
}

static void draw(void)
{
    const char *title = (tool->note != NULL) ? tool->note :
                                               ui_scheduleTool.name;

    if (tool->message != NULL)
        _ui_fieldMessage(title, tool->message);
    else if (tool->detail)
        drawDetail();
    else
        _ui_fieldList(title, tool->list.count, tool->selected, row);
}

const struct fieldTool ui_scheduleTool = {
    .name = "Schedules",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
};

#endif // CONFIG_EMCOM

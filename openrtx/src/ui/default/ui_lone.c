/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_LONE_WORKER

#include "core/graphics.h"
#include "core/log.h"
#include "core/lone_worker.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <stdio.h>

/*
 * Tools > More tools > Lone worker, and what it does in the background: ask,
 * warn, raise the alarm. docs/specs/lone-worker.md.
 */

#define MINUTE_S 60U
#define ASK_HZ 880
#define ASK_TICKS 10   ///< vp_tick() calls, 250 ms.
#define ASK_EVERY_S 5U ///< Between two beeps of the question.
#define COUNT_HZ 1200
#define COUNT_TICKS 12
#define SIREN_LOW_HZ 900
#define SIREN_HIGH_HZ 1500
#define SIREN_TICKS 36 ///< 900 ms: nearly without a gap.
#define TEXT_SIZE 64U
#define TIME_SIZE 16U

static const uint16_t options[] = {
    SETTING_LONE_TIME,
    SETTING_LONE_ANSWER,
    SETTING_LONE_ALARM,
};

static struct loneWorker worker;
static uint32_t shownAt; ///< Second of the last beep and drawing.
static uint8_t option;
static bool sent;        ///< The alarm was handed to the mode.

static uint32_t secondsLeft(void)
{
    return loneWorker_left(&worker, state.settings.loneTime,
                           state.settings.loneAnswer, (uint32_t)getTick());
}

/*
 * Not inlined: the copy of the status is large.
 */
static bool __attribute__((noinline)) dmrEmergencyRuns(void)
{
#ifdef CONFIG_DMR
    const rtxStatus_t status = rtx_getCurrentStatus();

    return status.dmrEmergencyOn != 0;
#else
    return false;
#endif
}

/*
 * What keeps the alarm chosen from being sent on the channel in use, NULL for
 * nothing. The radio decides again when it sends.
 */
static const char *problem(void)
{
    const settings_t *s = &state.settings;

    if (s->loneAlarm == LONE_ALARM_SOUND)
        return NULL;
    if (state.channel.rx_only)
        return "Receive only";

    if (s->loneAlarm == LONE_ALARM_DMR) {
        if (!rtx_isDmrMode(state.channel.mode))
            return "Not in DMR mode";
        if (s->dmr_id == 0)
            return "No DMR ID";
        if (s->dmrEmergency == DMR_EMERGENCY_OFF)
            return "Emergency is off";
    } else {
        if (state.channel.mode != OPMODE_APRS)
            return "Not in APRS mode";
        if (s->callsign[0] == '\0')
            return "No callsign";
    }

    return NULL;
}

static void sendAlarm(bool *sync_rtx)
{
    if (sent || (state.settings.loneAlarm == LONE_ALARM_SOUND)
        || (problem() != NULL))
        return;

    sent = true;
    log_write(LOG_LEVEL_WARN, "lone", "alarm sent");
#ifdef CONFIG_APRS_AUTO
    if (state.settings.loneAlarm == LONE_ALARM_APRS) {
        state.aprsSos = true;
        return;
    }
#endif
#ifdef CONFIG_DMR
    // The request switches it: one that runs already stays
    if (!dmrEmergencyRuns())
        _ui_dmrSignalRequest(KEY_ACTION_DMR_EMERGENCY, sync_rtx);
#else
    (void)sync_rtx;
#endif
}

/*
 * End what sendAlarm() began.
 */
static void endAlarm(bool *sync_rtx)
{
    if (!sent)
        return;

    sent = false;
#ifdef CONFIG_APRS_AUTO
    state.aprsSos = false;
#endif
#ifdef CONFIG_DMR
    if (dmrEmergencyRuns())
        _ui_dmrSignalRequest(KEY_ACTION_DMR_EMERGENCY, sync_rtx);
#else
    (void)sync_rtx;
#endif
}

static void beep(const uint8_t phase, const uint32_t second)
{
    // The speaker is not for the own transmission
    if (rtx_isTransmitting())
        return;

    if (phase == LONE_ALARM)
        vp_tone(((second % 2U) == 0) ? SIREN_LOW_HZ : SIREN_HIGH_HZ,
                SIREN_TICKS);
    else if (phase == LONE_COUNT)
        vp_tone(COUNT_HZ, COUNT_TICKS);
    else if ((secondsLeft() % ASK_EVERY_S) == 0)
        vp_tone(ASK_HZ, ASK_TICKS);
}

uint8_t _ui_loneTick(bool *sync_rtx)
{
    const uint32_t now = (uint32_t)getTick();
    const uint8_t before = worker.phase;

    // Speaking is a sign of life; with the knob off the radio is off
    if (platform_getPttStatus() || state.standby) {
        if (worker.phase != LONE_ALARM)
            loneWorker_alive(&worker, now);
    }

    const uint8_t phase = loneWorker_update(&worker, state.settings.loneTime,
                                            state.settings.loneAnswer, now);
    if ((before == LONE_ALARM) && (phase != LONE_ALARM))
        endAlarm(sync_rtx);
    if (phase == LONE_ALARM)
        sendAlarm(sync_rtx);
    if (phase < LONE_ASK)
        return (before < LONE_ASK) ? LONE_UI_NOTHING : LONE_UI_REDRAW;

    const uint32_t second = now / 1000U;
    if ((phase == before) && (second == shownAt))
        return LONE_UI_NOTHING;

    shownAt = second;
    beep(phase, second);
    if (phase == before)
        return LONE_UI_REDRAW;

    log_write(LOG_LEVEL_INFO, "lone", "phase %u", phase);
    return ((phase == LONE_ALARM)
            && (state.settings.loneAlarm != LONE_ALARM_SOUND)) ?
               LONE_UI_SEND :
               LONE_UI_WAKE;
}

bool _ui_loneKey(const kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.keys == 0)
        return false;

    const uint8_t phase = worker.phase;
    if (phase == LONE_ALARM) {
        // Not ended by a key pressed in a fall
        if ((msg.keys & KEY_ENTER) == 0)
            return false;
        endAlarm(sync_rtx);
    }

    loneWorker_alive(&worker, (uint32_t)getTick());
    // The answer does nothing else
    return phase >= LONE_ASK;
}

uint8_t ui_lonePhase(void)
{
    return worker.phase;
}

static void drawBig(const char *title, const char *big, const char *hint)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_WARNING), "%s", title);
    gfx_print(layout.line3_large_pos, layout.line3_large_font,
              TEXT_ALIGN_CENTER, theme_color(THEME_WARNING), "%s", big);
    _ui_fieldHint(hint);
}

static void countText(char *buf, const size_t size)
{
    const unsigned long left = secondsLeft();

    snprintf(buf, size, "%lu:%02lu", left / MINUTE_S, left % MINUTE_S);
}

/*
 * The second line of the alarm: whether it goes out, said as it is.
 */
static const char *alarmHint(void)
{
    if (state.settings.loneAlarm == LONE_ALARM_SOUND)
        return "Enter ends it";
    if (!sent)
        return problem();

    return state_txAllowed() ? "TX on. Enter ends it" : "TX blocked: unlock";
}

void _ui_drawLone(void)
{
    char time[TIME_SIZE];
    char text[TEXT_SIZE];
    const char *why = problem();

    countText(time, sizeof(time));
    switch (worker.phase) {
        case LONE_ASK:
            snprintf(text, sizeof(text), "Are you well? Press a key. %s", time);
            _ui_drawNoticeBox(text);
            break;
        case LONE_COUNT:
            if (state.settings.loneAlarm == LONE_ALARM_SOUND)
                drawBig("Alarm in", time, "Any key stops it");
            else
                drawBig("SENDS alarm in", time,
                        (why != NULL) ? why : "Any key stops it");
            break;
        case LONE_ALARM:
            why = alarmHint();
            drawBig(sent ? "Alarm" : "Alarm, not sent", "ALARM",
                    (why != NULL) ? why : "Enter ends it");
            break;
        default:
            break;
    }
}

/*
 * The tool
 */

static int enter(void)
{
    option = 0;
    return 0;
}

static bool onKey(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    option = _ui_fieldMove(option, ARRAY_SIZE(options), msg);
    if (msg.keys & (KEY_ENTER | KEY_RIGHT))
        _ui_settingsListChange(options[option], true);
    else if (msg.keys & KEY_LEFT)
        _ui_settingsListChange(options[option], false);

    return true;
}

static void optionRow(const size_t index, char *left, char *right,
                      const size_t size)
{
    _ui_settingsListLabel(left, (uint8_t)size, options[index]);
    _ui_settingsListValue(right, (uint8_t)size, options[index]);
}

static void draw(void)
{
    char time[TIME_SIZE];
    char hint[TEXT_SIZE];
    const char *why = problem();

    _ui_fieldList(ui_loneTool.name, ARRAY_SIZE(options), option, optionRow);
    if (why != NULL) {
        snprintf(hint, sizeof(hint), "Would not send: %s", why);
        _ui_fieldHint(hint);
    } else if ((state.settings.loneAlarm != LONE_ALARM_SOUND)
               && state.settings.lockPtt
               && (state.settings.txOwn == TX_OWN_MAIN)) {
        _ui_fieldHint("Locked keys block TX");
    } else if (worker.phase == LONE_WAIT) {
        countText(time, sizeof(time));
        snprintf(hint, sizeof(hint), "Asks in %s", time);
        _ui_fieldHint(hint);
    }
}

static bool tick(void)
{
    static uint32_t drawnAt;
    const uint32_t second = (uint32_t)getTick() / 1000U;

    if (second == drawnAt)
        return false;

    drawnAt = second;
    return true;
}

const struct fieldTool ui_loneTool = {
    .name = "Lone worker",
    .enter = enter,
    .key = onKey,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_LONE_WORKER

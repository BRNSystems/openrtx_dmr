/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_FIELD_H
#define UI_FIELD_H

#include "core/cps.h"
#include "core/input.h"
#include "core/position.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Tools > More tools: tools for use outdoors, each in a file of its own
 * behind the same few functions. The state of a tool is on the heap while it
 * is open.
 */

/**
 * A field tool.
 */
struct fieldTool {
    const char *name;
    int (*enter)(void);  ///< 0, or a negative errno value: it stays closed.
    void (*leave)(void); ///< Also called when the screen is left by force.
    /**
     * A key. It returns false when the tool is to be left, and sets home to
     * go to the main screen with the radio configured again.
     */
    bool (*key)(const kbd_msg_t msg, bool *home);
    void (*draw)(void);
    /**
     * Work done at each pass of the UI thread while it is open, NULL for
     * none. It returns true to draw the screen again.
     */
    bool (*tick)(void);
};

#ifdef CONFIG_MISSED_CALLS
extern const struct fieldTool ui_missedTool;

/**
 * Allocate the watch for missed calls. Called once at boot, after the event
 * log and the recorder.
 *
 * @return 0, or -ENOMEM: calls are not watched for.
 */
int _ui_missedInit(void);

/**
 * Follow the event log, at each pass of the UI thread.
 *
 * @return true when a call was put on the list.
 */
bool _ui_missedTick(void);

/**
 * Show the number of missed calls in the middle of the top bar, in turns
 * with the clock.
 *
 * @return false if there is none, or it is the turn of the clock.
 */
bool _ui_missedDrawTop(void);
#endif

#ifdef CONFIG_OVER_REPORT
extern const struct fieldTool ui_overReportTool;

/**
 * Follow the event log for the report of each over, at each pass of the UI
 * thread.
 *
 * @return true when the report came or went.
 */
bool _ui_overReportTick(void);

/**
 * The report of the last over, for the main screen.
 *
 * @param buf: the text, OVER_REPORT_LINE_SIZE bytes hold any.
 * @param size: its bytes.
 * @return false if none is to be shown.
 */
bool _ui_overReportLine(char *buf, const size_t size);
#endif

#ifdef CONFIG_SATELLITES
extern const struct fieldTool ui_satellitesTool;

/**
 * Follow the satellite chosen, at each pass of the UI thread.
 *
 * @param sync_rtx: set when the frequencies have changed.
 */
void _ui_satellitesFollow(bool *sync_rtx);

/**
 * Show the satellite followed in the middle of the top bar.
 *
 * @return false if there is none.
 */
bool _ui_satellitesDrawTop(void);
#endif

#ifdef CONFIG_RADAR
extern const struct fieldTool ui_radarTool;
#endif

#ifdef CONFIG_MAP
extern const struct fieldTool ui_mapTool;
#endif

extern const struct fieldTool ui_placeTool;

#ifdef CONFIG_AUDIO_SPECTRUM
extern const struct fieldTool ui_spectrumTool;
extern const struct fieldTool ui_audioScopeTool;
extern const struct fieldTool ui_toneTool;
#endif

#ifdef CONFIG_QR_CODE
extern const struct fieldTool ui_qrTool;
#endif

#ifdef CONFIG_BATTERY_LOG
extern const struct fieldTool ui_batteryTool;
#endif

extern const struct fieldTool ui_fixedTool;

#ifdef CONFIG_CONVERTER
extern const struct fieldTool ui_converterTool;
#endif

#ifdef CONFIG_MORSE_TRAINER
extern const struct fieldTool ui_morseTool;
#endif

#ifdef CONFIG_PARROT
extern const struct fieldTool ui_relayTool;

/**
 * Text of the top bar of the main screen while the radio relays by itself.
 *
 * @return the text, or NULL.
 */
const char *_ui_relayMark(void);
#endif

#ifdef CONFIG_LONE_WORKER
extern const struct fieldTool ui_loneTool;

/**
 * What the timer wants of the screen.
 */
enum loneUi {
    LONE_UI_NOTHING = 0,
    LONE_UI_REDRAW, ///< Draw it again.
    LONE_UI_WAKE,   ///< Light it as well.
    LONE_UI_SEND,   ///< And go to the main screen, where the radio may send.
};

/**
 * Follow the lone worker timer, docs/specs/lone-worker.md, at each pass of the
 * UI thread: beep, raise the alarm.
 *
 * @param sync_rtx: set when the radio has to be configured again.
 * @return enum loneUi.
 */
uint8_t _ui_loneTick(bool *sync_rtx);

/**
 * A key, the first of all to see it: a sign of life.
 *
 * @param msg: the key.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if it answered the timer and is not to do anything else.
 */
bool _ui_loneKey(const kbd_msg_t msg, bool *sync_rtx);

/**
 * Draw the question, the countdown or the alarm over the screen.
 */
void _ui_drawLone(void);
#endif

#ifdef CONFIG_TOTP
extern const struct fieldTool ui_totpTool;
#endif

#ifdef CONFIG_PROFILES
extern const struct fieldTool ui_profileTool;
#endif

#ifdef CONFIG_ZONE_PLACES
extern const struct fieldTool ui_zonePlaceTool;

/**
 * Follow the areas of the zones, docs/specs/zone-places.md, at each pass of
 * the UI thread.
 *
 * @param editing: something is typed on the main screen, or its macro menu
 * is open.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if the screen has to be drawn again.
 */
bool _ui_zonePlaceTick(const bool editing, bool *sync_rtx);

/**
 * A key, before the screen gets it: it answers the question.
 *
 * @param msg: the key.
 * @param locked: the keys are locked, it only ends the question.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if the key was used up.
 */
bool _ui_zonePlaceKey(const kbd_msg_t msg, const bool locked, bool *sync_rtx);

/**
 * Draw the question, or the name of the zone, over any screen.
 */
void _ui_drawZonePlaceNotice(void);

/**
 * Go to the first channel of a zone from a main screen, ui.c.
 *
 * @param pos: position in the codeplug.
 * @param sync_rtx: set when the radio has to be configured again.
 */
void _ui_goToZone(const uint16_t pos, bool *sync_rtx);
#endif

#ifdef CONFIG_SHORTCUTS
extern const struct fieldTool ui_shortcutTool;
extern const struct fieldTool ui_settingTool; ///< One setting, not in the menu.

/**
 * Do what a digit stands for, docs/specs/shortcuts.md.
 *
 * @param digit: the digit.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return false if the digit has no shortcut.
 */
bool _ui_shortcutRun(const uint8_t digit, bool *sync_rtx);

/**
 * End the message of a shortcut after its time, at each pass of the UI
 * thread.
 *
 * @return true if the screen has to be drawn again.
 */
bool _ui_shortcutTick(void);

/**
 * Draw the message of a shortcut over any screen, if there is one.
 */
void _ui_drawShortcutNotice(void);

/*
 * What a shortcut needs of the menus, ui.c
 */

/**
 * @param index: from 0: the main menu, then the field tools.
 * @return the name of the entry, NULL past the last one.
 */
const char *_ui_menuEntryName(const size_t index);

/**
 * Open an entry of the main menu or a field tool.
 *
 * @param name: its name, in upper or lower case.
 * @return false if there is none.
 */
bool _ui_openMenuEntry(const char *name);

/**
 * Open a field tool from the main screen or the main menu.
 *
 * @param tool: the tool.
 */
void _ui_openFieldTool(const struct fieldTool *tool);

/**
 * Run an action of the F1 key on the main screen, also from the main menu.
 *
 * @param action: enum keyAction.
 * @param sync_rtx: set when the radio has to be configured again.
 */
void _ui_runAction(const uint8_t action, bool *sync_rtx);
#endif

#ifdef CONFIG_EMCOM
extern const struct fieldTool ui_paceTool;

/**
 * @return true while the PACE plan is open: F1 reads it aloud.
 */
bool _ui_paceOpen(void);

extern const struct fieldTool ui_rollTool;

extern const struct fieldTool ui_scheduleTool;

/**
 * Follow the schedules, docs/specs/emcom.md, at each pass of the UI thread:
 * remind, tune to a channel and back.
 *
 * @param editing: something is typed on the main screen, or its macro menu
 * is open.
 * @param wake: set to light the screen for a reminder.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if the screen has to be drawn again.
 */
bool _ui_scheduleTick(const bool editing, bool *wake, bool *sync_rtx);

/**
 * A key, before the screen gets it: it ends the reminder, and on a main
 * screen the listening to the channel of a schedule.
 *
 * @param msg: the key.
 * @param locked: the keys are locked or the macro menu has them, only the
 * reminder ends.
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if the key was used up.
 */
bool _ui_scheduleKey(const kbd_msg_t msg, const bool locked, bool *sync_rtx);

/**
 * Have the scan of the standby start when the radio is back from the channel
 * of a schedule.
 *
 * @return false if it is not on one: the scan may start.
 */
bool _ui_scheduleDeferScan(void);

/**
 * @return the user's own channel while the radio is on that of a schedule,
 * which is then in state.channel; else NULL.
 */
channel_t *_ui_scheduleHome(void);

/**
 * The user tuned to a channel on purpose: a schedule that still waits for a
 * quiet moment does not tune away from it.
 */
void _ui_scheduleSkip(void);

/**
 * Show until when the radio listens to the channel of a schedule in the
 * middle of the top bar.
 *
 * @return false if it does not.
 */
bool _ui_scheduleDrawTop(void);

/**
 * Draw the reminder over any screen, if there is one.
 */
void _ui_drawScheduleNotice(void);
#endif

/**
 * Open the field tools.
 *
 * @return 0.
 */
int _ui_fieldEnter(void);

/**
 * Open one of them without their menu: leaving it leaves them all.
 *
 * @param tool: the tool.
 * @return 0, or a negative errno value.
 */
int _ui_fieldOpen(const struct fieldTool *tool);

/**
 * @param index: place in the menu.
 * @return the tool, NULL past the last one.
 */
const struct fieldTool *_ui_fieldTool(const size_t index);

/**
 * Close them. Safe when they are closed.
 */
void _ui_fieldExit(void);

/**
 * A key in the field tools.
 *
 * @param msg: the key.
 * @param home: set to go to the main screen, the radio configured again.
 * @return false when they are left.
 */
bool _ui_fieldKey(const kbd_msg_t msg, bool *home);

/**
 * Open the help page of the selected tool, or of the selected option of
 * their settings.
 *
 * @return 0, -ENOENT when another tool is open, or -ENOMEM.
 */
int _ui_fieldHelp(void);

/**
 * Draw the field tool that is open, or their menu.
 */
void _ui_drawField(void);

/**
 * What the field tools do at each pass of the UI thread, whatever the screen.
 *
 * @param sync_rtx: set when the radio has to be configured again.
 * @return true if the screen has to be drawn again.
 */
bool _ui_fieldTick(bool *sync_rtx);

/**
 * Let a field tool use the middle of the top bar of the main screen.
 *
 * @return true if it did.
 */
bool _ui_fieldDrawTop(void);

/**
 * Text of a row of a list.
 *
 * @param index: the row.
 * @param left: buffer of the text on the left.
 * @param right: buffer of the text on the right, may be left empty.
 * @param size: bytes of each buffer.
 */
typedef void (*fieldRow_t)(const size_t index, char *left, char *right,
                           const size_t size);

/**
 * Draw a list with a selected row, scrolled to show it.
 *
 * @param title: drawn at the top.
 * @param count: rows.
 * @param selected: the selected one.
 * @param row: gives the texts.
 */
void _ui_fieldList(const char *title, const size_t count, const size_t selected,
                   fieldRow_t row);

/**
 * Whether the radio may be tuned elsewhere by itself: no message, other side
 * of dual watch, satellite, roaming or text repeater needs it. The caller
 * looks at the screen, the keys, the squelch, a scan and the schedules.
 */
bool _ui_fieldRadioFree(void);

/**
 * Draw a title at the top.
 */
void _ui_fieldTitle(const char *title);

/**
 * Draw a title, and a message in the middle of the screen.
 */
void _ui_fieldMessage(const char *title, const char *message);

/**
 * Draw a text from the second line down, wrapped, four lines at most.
 */
void _ui_fieldText(const char *text);

/**
 * Draw a hint, such as what the keys do, in the bottom line.
 */
void _ui_fieldHint(const char *hint);

/**
 * Move a selection with the arrows or the knob, wrapping around.
 *
 * @param selected: the selected row.
 * @param count: rows, not 0.
 * @param msg: the key.
 * @return the row selected now.
 */
uint8_t _ui_fieldMove(const uint8_t selected, const size_t count,
                      const kbd_msg_t msg);

/**
 * The clock, UTC, as seconds since 2000.
 *
 * @param time: the clock, of state or last_state.
 * @return the seconds, 0 if it was never set.
 */
uint32_t _ui_fieldClock(const datetime_t *time);

/**
 * On the GPS screen: the fixed position in the bottom line, while it is used.
 */
void _ui_fieldDrawFixed(void);

/**
 * An angle as decimal degrees.
 *
 * @param buf: the text, "-179.12345".
 * @param size: its bytes.
 * @param microdegrees: the angle.
 */
void _ui_fieldDegrees(char *buf, const size_t size, const int32_t microdegrees);

/**
 * A time as local hours and minutes.
 *
 * @param buf: the text, "12:34".
 * @param size: its bytes.
 * @param time: UTC seconds since 2000.
 */
void _ui_fieldTime(char *buf, const size_t size, const uint32_t time);

#endif // UI_FIELD_H

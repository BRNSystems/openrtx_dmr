/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_FIELD_H
#define UI_FIELD_H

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

extern const struct fieldTool ui_placeTool;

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

#ifdef CONFIG_TOTP
extern const struct fieldTool ui_totpTool;
#endif

/**
 * Open the field tools.
 *
 * @return 0.
 */
int _ui_fieldEnter(void);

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
 * Draw a title at the top.
 */
void _ui_fieldTitle(const char *title);

/**
 * Draw a title, and a message in the middle of the screen.
 */
void _ui_fieldMessage(const char *title, const char *message);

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

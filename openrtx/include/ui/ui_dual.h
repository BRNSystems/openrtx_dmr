/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_DUAL_H
#define UI_DUAL_H

#include "core/cps.h"
#include "core/input.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A/B sides and dual watch of the default UI (docs/specs/dual-watch.md), on
 * top of core/dualwatch.h. The side shown lives in state.channel and the
 * fields around it, as without dual watch; the other side is parked in
 * state.dualOther. While dual watch looks at the other side, state.dualAway
 * is set and the rtx is configured from it; the UI never calls the radio.
 * All functions but ui_dualVfoA() run in the UI thread with the state mutex
 * held.
 */

/**
 * Dual watch settings in the radio settings menu.
 */
enum uiDualSetting {
    UI_DUAL_WATCH = 0, ///< On or off.
    UI_DUAL_MODE,      ///< enum dualMode.
    UI_DUAL_QUIET,     ///< Quiet time before peeks.
    UI_DUAL_INTERVAL,  ///< Time between peeks.
    UI_DUAL_HANG,      ///< Hold time after a signal on the other side.
    UI_DUAL_GUARD,     ///< Settling time after a retune.
    UI_DUAL_ALERT,     ///< When the stay mode alerts, enum dualAlert.
    UI_DUAL_PTT,       ///< Where PTT transmits while holding, enum dualPtt.
    UI_DUAL_LIST,      ///< Scan list also watched, 0 for none.
    UI_DUAL_ROUND,     ///< enum dualRound.
};

/**
 * Advance dual watch; call it on every pass of the UI thread. Applies a side
 * change asked by the host link, goes home on PTT, off the main screens and
 * while a scan runs.
 *
 * @param editMode: the main screen edits a text field.
 * @param sync_rtx: set when the rtx needs another channel.
 */
void ui_dualUpdate(bool editMode, bool *sync_rtx);

/**
 * Run dual watch whatever its setting says, or follow the setting again.
 *
 * @param on: run it.
 */
void ui_dualForce(bool on);

/**
 * A key on the main VFO or MEM screen: go home if the other side is tuned,
 * and count home as busy from now. The key then works as usual.
 *
 * @param sync_rtx: set when the rtx needs another channel.
 */
void ui_dualKey(bool *sync_rtx);

/**
 * A key with MONI held, on a main screen: MONI + '*' shows the other side,
 * MONI + '#' turns dual watch on or off.
 *
 * @param msg: the key event.
 * @param sync_rtx: set when the rtx needs another channel.
 * @return true if the key was used.
 */
bool ui_dualMacroKey(kbd_msg_t msg, bool *sync_rtx);

/**
 * VFO of side A, to be stored as the VFO; also copies side B's VFO into the
 * settings. Called from ui_flushSettings().
 *
 * @param shownVfo: VFO of the side shown.
 * @return side A's VFO.
 */
const channel_t *ui_dualVfoA(const channel_t *shownVfo);

/**
 * Draw the sides in the middle of the top bar of a main screen, when dual
 * watch is on or side B is shown.
 *
 * @return true if drawn, else the caller draws the clock there.
 */
bool ui_dualDrawTop(void);

/**
 * Change a dual watch setting from the radio settings menu.
 *
 * @param item: enum uiDualSetting.
 * @param msg: the key event: up, down, left and right step it.
 */
void ui_dualEditSetting(uint8_t item, kbd_msg_t msg);

/**
 * Print the value of a dual watch setting.
 *
 * @param buf: destination.
 * @param maxLen: size of buf.
 * @param item: enum uiDualSetting.
 * @param settings: settings to print from.
 */
void ui_dualSettingValue(char *buf, uint8_t maxLen, uint8_t item,
                         const settings_t *settings);

#ifdef __cplusplus
}
#endif

#endif // UI_DUAL_H

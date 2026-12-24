/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_SCAN_H
#define UI_SCAN_H

#include "core/settings.h"
#include "core/input.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Channel scan of the default UI (docs/specs/scan.md), on top of
 * core/scan.h. On the VFO screen it scans the VFO edges, on the MEM screen
 * the current bank or all channels. The UI applies each channel to
 * state.channel and asks for an rtx sync; it never calls the radio. All
 * functions run in the UI thread with the state mutex held.
 */

/**
 * Scan settings in the radio settings menu.
 */
enum uiScanSetting {
    UI_SCAN_RESUME = 0, ///< Resume rule, enum scanResume.
    UI_SCAN_HANG,       ///< Hang time.
    UI_SCAN_DWELL,      ///< Dwell time.
    UI_SCAN_LOWER,      ///< VFO scan lower edge.
    UI_SCAN_UPPER,      ///< VFO scan upper edge.
};

/**
 * Handle a key on the main VFO or MEM screen. '*' starts a scan; while it
 * runs, '*' deletes the channel for this scan and moves on, ESC ends it,
 * and any other key ends it, then works as usual.
 *
 * @param msg: the key event.
 * @param locked: the keypad is locked.
 * @param sync_rtx: set when the rtx needs the new channel.
 * @return true if the key was used by the scan.
 */
bool ui_scanKey(kbd_msg_t msg, bool locked, bool *sync_rtx);

/**
 * Advance a running scan; call it on every pass of the UI thread. Ends the
 * scan on PTT or when the main screen is left.
 *
 * @param sync_rtx: set when the rtx needs the new channel.
 */
void ui_scanUpdate(bool *sync_rtx);

/**
 * @return true while a scan runs.
 */
bool ui_scanRunning(void);

/**
 * Change a scan setting from the radio settings menu.
 *
 * @param item: enum uiScanSetting.
 * @param msg: the key event: up and down for big steps, left and right for
 * small ones.
 * @param vfoFrequency: VFO RX frequency, the start of an edge not set yet.
 */
void ui_scanEditSetting(uint8_t item, kbd_msg_t msg, uint32_t vfoFrequency);

/**
 * Print the value of a scan setting.
 *
 * @param buf: destination.
 * @param maxLen: size of buf.
 * @param item: enum uiScanSetting.
 * @param settings: settings to print from.
 */
void ui_scanSettingValue(char *buf, uint8_t maxLen, uint8_t item,
                         const settings_t *settings);

#ifdef __cplusplus
}
#endif

#endif // UI_SCAN_H

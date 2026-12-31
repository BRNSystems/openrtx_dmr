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
 * the scan list of the channel, else the current bank or all channels. The UI applies each channel to
 * state.channel and asks for an rtx sync; it never calls the radio. All
 * functions run in the UI thread with the state mutex held.
 */

/**
 * Scan settings in the radio settings menu.
 */
enum uiScanSetting {
    UI_SCAN_RESUME = 0,       ///< Resume rule, enum scanResume.
    UI_SCAN_HANG,             ///< Hang time.
    UI_SCAN_DWELL,            ///< Dwell time.
    UI_SCAN_LOWER,            ///< VFO scan lower edge.
    UI_SCAN_UPPER,            ///< VFO scan upper edge.
    UI_SCAN_PTT,              ///< PTT while seeking, enum scanPtt.
    UI_SCAN_PRIORITY,         ///< Priority channel.
    UI_SCAN_PRIORITY_TIME,    ///< Priority look interval.
    UI_SCAN_PRIORITY_ON_STOP, ///< Priority looks while stopped.
    UI_SCAN_GUARD,            ///< Activity ignored after a retune.
    UI_SCAN_LISTEN_FM, ///< Listening times, in enum scanListenKind order.
    UI_SCAN_LISTEN_TONE,
    UI_SCAN_LISTEN_DMR,
    UI_SCAN_LISTEN_M17,
    UI_SCAN_LISTEN_YSF,
    UI_SCAN_DELETE, ///< How long a delete lasts, enum scanDelete.
    UI_SCAN_LIST,   ///< Use the scan list of the channel.
};

/**
 * Handle a key on the main VFO or MEM screen. '*' starts a scan; while it
 * runs, '*' deletes the channel, for this scan or until power-off, and
 * moves on, ESC ends it,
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
 * Run a request of the host link (EVENT_HOST with HOST_EVENT_SCAN). A start
 * needs the main screen of its list and no TX; the host link reads the
 * outcome in state.scanReport.
 *
 * @param request: enum scanRequest.
 * @param sync_rtx: set when the rtx needs the new channel.
 */
void ui_scanHostRequest(uint32_t request, bool *sync_rtx);

/**
 * End the scan, if one runs, as for the power-off: on the channel it stopped
 * on, else on the one it began on.
 */
void ui_scanEnd(void);

/**
 * @return true while a scan runs.
 */
bool ui_scanRunning(void);

/**
 * @return true while a scan has the priority channel tuned.
 */
bool ui_scanOnPriority(void);

/**
 * Handle a key on the channel list: '*' puts a channel left out until
 * power-off back, else marks or unmarks the channel to skip, '#' makes it the priority channel, or no longer.
 *
 * @param msg: the key event.
 * @param channel: channel index of the selected entry.
 * @return true if the key was used.
 */
bool ui_scanChannelKey(kbd_msg_t msg, uint16_t channel);

/**
 * Marks of a channel in the channel list.
 *
 * @param channel: channel index.
 * @return "P" for the priority channel, then "x" for a skipped one or "-"
 * for one left out until power-off, then a space; "" without a mark.
 */
const char *ui_scanChannelMark(uint16_t channel);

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

/**
 * Whether an operating mode is built into this firmware and can be detected
 * by the scan: FM, and DMR, M17 and YSF where built.
 *
 * @param mode: enum opmode.
 * @return true if a scan or dual watch can listen for it.
 */
bool ui_scanModeBuilt(uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif // UI_SCAN_H

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * This function initialises the User Interface, starting the
 * Finite State Machine describing the user interaction.
 */
void ui_init();

/**
 * This function writes the OpenRTX splash screen image into the framebuffer
 * centered in the screen space.
 */
void ui_drawSplashScreen();

/**
 * This function updates the local copy of the radio state
 * the local copy is called last_state
 * and is accessible from all the UI code as extern variable.
 */
void ui_saveState();

/**
 * This function advances the User Interface FSM, basing on the
 * current radio state and the keys pressed.
 *
 * @param sync_rtx: If true RTX needs to be synchronized
 */
void ui_updateFSM(bool *sync_rtx);

/**
 * Save settings and the VFO once an applied change has settled, through
 * state_flushSettings(). Each UI picks which channel is the VFO. Call
 * periodically from the UI thread, outside the state lock.
 */
void ui_flushSettings(void);

#ifdef CONFIG_SMS_HISTORY
/** Persist a queued received message after releasing the shared state lock. */
void ui_flushSmsHistory(void);
#endif

/**
 * This function redraws the GUI based on the last radio state.
 *
 * @return true if GUI has been updated and a screen render is necessary.
 */
bool ui_updateGUI();

/**
 * Push an event to the UI event queue.
 *
 * @param type: event type.
 * @param data: event data.
 * @return true on success false on failure.
 */
bool ui_pushEvent(const uint8_t type, const uint32_t data);

/**
 * This function terminates the User Interface.
 */
void ui_terminate();

/**
 * Put the user's channel back into the state at once, if the radio is on that
 * of a schedule (CONFIG_EMCOM), and have the radio configured. Any thread:
 * the caller holds the state mutex, under which the UI thread follows the
 * schedules.
 */
void ui_scheduleEnd(void);

/**
 * Read a VFO for the host link: side A is the VFO of the main screen, side
 * B the other side of the A/B display. Call with the state mutex held.
 *
 * @param sideB: false for side A, true for side B.
 * @param vfo: filled with the VFO.
 */
void ui_hostVfoGet(const bool sideB, channel_t *vfo);

/**
 * Write a VFO for the host link, into the copy that holds it. Call with the
 * state mutex held.
 *
 * @param sideB: false for side A, true for side B.
 * @param vfo: the new VFO, already checked.
 * @return true if it is the VFO tuned: the rtx needs a sync.
 */
bool ui_hostVfoSet(const bool sideB, const channel_t *vfo);

#ifdef __cplusplus
}
#endif

#endif /* UI_H */

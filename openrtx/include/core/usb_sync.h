/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USB_SYNC_H
#define USB_SYNC_H

#include <stdbool.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the radio does around USB Files (docs/specs/config-files.md): before
 * the PC sees the files the settings are saved and the codeplug is
 * exported; once they are hidden again, what the PC changed is applied.
 * Exporting and reading a large codeplug takes seconds, so both run in a
 * thread that exists only for that time, or in the calling thread when
 * there is no memory for one. Nothing starts while the radio transmits: it
 * is put off, not lost. All functions are for the UI thread.
 */

/**
 * What is going on, for the UI to show.
 */
enum usbSyncPhase {
    USB_SYNC_IDLE = 0, ///< Nothing to do.
    USB_SYNC_WAITING,  ///< Put off until the radio stops transmitting.
    USB_SYNC_EXPORT,   ///< The files are being written for the PC.
    USB_SYNC_APPLY,    ///< The files the PC changed are being read.
};

/**
 * USB Files was opened: write the files, then have usbSync_poll() say so.
 * What a session before it left to apply is applied first.
 */
void usbSync_open(void);

/**
 * USB Files was left.
 *
 * @param shown: whether the PC had the files, which are then compared and
 * applied.
 */
void usbSync_close(const bool shown);

/**
 * Do the next step. Call periodically, outside the state lock.
 *
 * @param vfo: the VFO channel to save, as for state_flushSettings().
 * @param transmitting: the radio transmits, or is about to.
 * @return true once the files are written and USB Files is still open: the
 * caller shows them to the PC.
 */
bool usbSync_poll(const channel_t *vfo, const bool transmitting);

/**
 * @return what is going on. Unless it is USB_SYNC_IDLE the settings must
 * not be saved, since that would undo the change of the PC.
 */
enum usbSyncPhase usbSync_phase(void);

/**
 * At power-off, once the other threads ended and before the settings are
 * saved: finish what runs, and apply what was put off.
 */
void usbSync_finish(void);

#ifdef __cplusplus
}
#endif

#endif // USB_SYNC_H

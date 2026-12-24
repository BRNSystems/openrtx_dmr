/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTERFACES_USB_FILES_H
#define INTERFACES_USB_FILES_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The USB port as an MTP device showing the flash file system (core/mtp.h)
 * instead of the serial port, on targets with CONFIG_USB_MTP
 * (docs/specs/mtp.md). While it is shown there is no serial port and no
 * host link. Called from the UI thread.
 */

/**
 * Start the MTP thread and switch the port to MTP.
 *
 * @return 0, -EBUSY if shown already, -ENODEV without a mounted volume,
 * -ENOMEM, or the thread's error; on failure the port stays the serial
 * port.
 */
int usbFiles_start(void);

/**
 * Stop the MTP thread after the transfer in progress, free its memory and
 * switch the port back to the serial port. Nothing when not shown.
 */
void usbFiles_stop(void);

/**
 * @return true while the files are shown.
 */
bool usbFiles_active(void);

/**
 * @return true once the PC closed the session it had opened (or reset the
 * device): the UI may then call usbFiles_stop().
 */
bool usbFiles_closed(void);

#ifdef __cplusplus
}
#endif

#endif // INTERFACES_USB_FILES_H

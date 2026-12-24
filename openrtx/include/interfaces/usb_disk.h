/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTERFACES_USB_DISK_H
#define INTERFACES_USB_DISK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The USB port as a mass storage device showing the disk of core/msc.h,
 * instead of the serial port, on targets with CONFIG_USB_MSC
 * (docs/specs/flash-files.md "Mass storage"). While it is shown there is
 * no serial port and no host link. Called from the UI thread.
 */

/**
 * Open the disk, start its thread and switch the port to mass storage.
 *
 * @param sectors: the size of a new disk, msc_diskSectors().
 * @return 0, -EBUSY if shown already, or msc_open()'s error (the port then
 * stays the serial port).
 */
int usbDisk_start(const uint32_t sectors);

/**
 * Stop the disk thread after the command in progress, close the disk and
 * switch the port back to the serial port. Nothing when not shown.
 */
void usbDisk_stop(void);

/**
 * @return true while the disk is shown.
 */
bool usbDisk_active(void);

/**
 * @return true once the PC ejected the disk: the UI then calls
 * usbDisk_stop().
 */
bool usbDisk_ejected(void);

#ifdef __cplusplus
}
#endif

#endif // INTERFACES_USB_DISK_H

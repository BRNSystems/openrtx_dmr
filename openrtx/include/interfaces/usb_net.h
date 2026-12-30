/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTERFACES_USB_NET_H
#define INTERFACES_USB_NET_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The USB port as a network card (core/netbridge.h) instead of the serial
 * port, on targets with CONFIG_USB_NET (docs/specs/ip-over-dmr.md). While it
 * is shown the host link runs over UDP. Called from the UI thread.
 */

/**
 * Start the network thread and switch the port to a network card.
 *
 * @param ownId: own DMR ID, 0 if there is none.
 * @return 0, -EBUSY if the port is not the serial port, -ENOMEM, or the
 * thread's error; on failure the port stays the serial port.
 */
int usbNet_start(const uint32_t ownId);

/**
 * Stop the thread, free its memory and switch the port back to the serial
 * port. Nothing when not shown.
 */
void usbNet_stop(void);

/**
 * @return true while the port is a network card.
 */
bool usbNet_active(void);

#ifdef __cplusplus
}
#endif

#endif // INTERFACES_USB_NET_H

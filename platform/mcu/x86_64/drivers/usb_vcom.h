/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USB_VCOM_H
#define USB_VCOM_H

#include <stdint.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * USB virtual serial port of the radios, on Linux: a pseudo-terminal, whose
 * device is linked at VCOM_LINK. Same interface as the MCU drivers.
 */

#define VCOM_LINK "/tmp/openrtx_hostlink" ///< Link to the pseudo-terminal.

/**
 * Open the pseudo-terminal, raw, and link it at VCOM_LINK.
 *
 * @return zero on success, negative value on failure.
 */
int vcom_init();

/**
 * Write a block of data, giving up after 500 ms if no one reads, as the MCU
 * drivers do.
 *
 * @param buf: data to write.
 * @param len: data length.
 * @return number of bytes written or a negative number on failure.
 */
ssize_t vcom_writeBlock(const void *buf, size_t len);

/**
 * Read a block of data, nonblocking.
 *
 * @param buf: destination.
 * @param len: size of buf.
 * @return number of bytes read, possibly 0, or a negative number on failure.
 */
ssize_t vcom_readBlock(void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* USB_VCOM_H */

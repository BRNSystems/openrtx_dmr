/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCAN_LIST_H
#define SCAN_LIST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Contents of the scan lists, which a channel names by number
 * (channel_t.scanList_index). The codeplug formats store the number only,
 * so the lists are in a file of the volume (core/fs.h): records of
 * SCAN_LIST_MAX little-endian 16-bit channel numbers from 1, list 1 first,
 * a 0 ending a shorter list. Needs CONFIG_FLASH_FS; not to be called from
 * the rtx thread.
 */

#define SCAN_LIST_PATH "/cps/scanlists.bin" ///< File of the lists.
#define SCAN_LIST_MAX 32                    ///< Channels in a list.

/**
 * Read a scan list.
 *
 * @param list: number of the list, from 1; 0 is no list.
 * @param channels: filled with up to max channel indices, from 0.
 * @param max: room in channels.
 * @return the number of channels, -ENOENT for no list, no file or a list
 * past its end, or the error of the file system.
 */
int scanList_read(const uint16_t list, uint32_t *channels, const size_t max);

/**
 * Write a scan list, creating the file or extending it with empty lists as
 * needed.
 *
 * @param list: number of the list, from 1.
 * @param channels: channel indices, from 0.
 * @param count: number of channels, 0 empties the list.
 * @return 0 on success, -EINVAL for list 0 or a channel index of 65535 or
 * more, -ENOSPC for more than SCAN_LIST_MAX channels, or the error of the
 * file system.
 */
int scanList_write(const uint16_t list, const uint32_t *channels,
                   const size_t count);

/**
 * Take a channel out of every scan list.
 *
 * @param channel: channel index, from 0.
 * @return 0 on success, also without any list, or the error of the file
 * system.
 */
int scanList_dropChannel(const uint32_t channel);

#ifdef __cplusplus
}
#endif

#endif // SCAN_LIST_H

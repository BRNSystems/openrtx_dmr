/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCAN_SKIP_H
#define SCAN_SKIP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Channels marked to be left out of every scan. The storage behind this
 * interface is the settings (up to SCAN_SKIP_SLOTS channels, saved with
 * them) until the settings move to the file system, which replaces it with
 * a file without changing the interface. Callers hold the state mutex, or
 * run in the UI thread inside ui_updateFSM().
 */

/**
 * @param channel: channel index, as for cps_readChannel().
 * @return true if the channel is marked to skip.
 */
bool scanSkip_get(uint16_t channel);

/**
 * Mark or unmark a channel.
 *
 * @param channel: channel index, below UINT16_MAX.
 * @param skip: true to mark it.
 * @return 0 on success, -ENOSPC when no more channels can be marked,
 * -EINVAL for an index out of range.
 */
int scanSkip_set(uint16_t channel, bool skip);

/**
 * Leave a channel out of every scan until the radio is turned off, or put it
 * back. Kept in RAM only, apart from the marks above.
 *
 * @param channel: channel index, below UINT16_MAX.
 * @param exclude: true to leave it out.
 * @return 0 on success, -ENOSPC when no more channels can be left out,
 * -EINVAL for an index out of range.
 */
int scanSkip_exclude(uint16_t channel, bool exclude);

/**
 * @param channel: channel index, as for cps_readChannel().
 * @return true if the channel is left out until power-off.
 */
bool scanSkip_excluded(uint16_t channel);

/**
 * Unmark every channel, and put back those left out until power-off.
 */
void scanSkip_clear(void);

/**
 * @return the number of channels marked.
 */
uint8_t scanSkip_count(void);

#ifdef __cplusplus
}
#endif

#endif // SCAN_SKIP_H

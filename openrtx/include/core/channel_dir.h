/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHANNEL_DIR_H
#define CHANNEL_DIR_H

#include <stdint.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Talkaround and reverse on a repeater channel (docs/specs/fm-everyday.md):
 * the working copy of the channel is changed, the codeplug is not.
 */

/**
 * How a repeater channel is used.
 */
enum channelDir {
    CHANNEL_DIR_NORMAL = 0, ///< As stored.
    CHANNEL_DIR_DIRECT,     ///< Talkaround: TX on the RX frequency.
    CHANNEL_DIR_REVERSE,    ///< RX and TX frequencies and tones swapped.
    CHANNEL_DIR_NUM,        ///< Number of ways, not one.
};

/**
 * Tell how a channel is used.
 *
 * @param ch: the channel in use.
 * @param stored: the same channel in the codeplug.
 * @return enum channelDir, CHANNEL_DIR_NORMAL also for any other change.
 */
uint8_t channelDir_get(const channel_t *ch, const channel_t *stored);

/**
 * Use a channel in another way. Only frequencies and FM tones are changed.
 *
 * @param ch: the channel in use, changed.
 * @param stored: the same channel in the codeplug.
 * @param dir: enum channelDir.
 * @return 0, or -EINVAL if the stored channel is simplex or dir unknown.
 */
int channelDir_set(channel_t *ch, const channel_t *stored, const uint8_t dir);

#ifdef __cplusplus
}
#endif

#endif // CHANNEL_DIR_H

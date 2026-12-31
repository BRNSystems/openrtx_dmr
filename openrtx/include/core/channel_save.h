/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHANNEL_SAVE_H
#define CHANNEL_SAVE_H

#include <stddef.h>
#include <stdint.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Making a channel of what the radio is tuned to, docs/specs/channel-tools.md.
 * Reads and writes the codeplug, but for channelSave_tuned(): never from the
 * rtx thread.
 */

/**
 * The channel in use as it would be stored: with the TX power and the DMR
 * timeslot in use now. The caller holds the state mutex, or is the UI thread.
 *
 * @param channel: filled with it, the name still that of the channel in use.
 */
void channelSave_tuned(channel_t *channel);

/**
 * Name a channel after its receive frequency, and its mode if that is not FM,
 * with a number behind if there is a channel of that name.
 *
 * @param channel: the channel, its name is replaced.
 */
void channelSave_name(channel_t *channel);

/**
 * Store a new channel in the first free slot.
 *
 * @param channel: the channel, with a name.
 * @return its position, or a negative errno value.
 */
int channelSave_store(const channel_t *channel);

/**
 * Put a channel at the end of a zone.
 *
 * @param zone: the zone.
 * @param position: position of the channel.
 * @return 0, -ENOSPC for a full zone, or another negative errno value.
 */
int channelSave_addToZone(const uint16_t zone, const uint16_t position);

#ifdef __cplusplus
}
#endif

#endif // CHANNEL_SAVE_H

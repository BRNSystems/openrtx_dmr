/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TUNE_TARGET_H
#define TUNE_TARGET_H

#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Where to tune, as text in the files of the emergency tools
 * (docs/specs/emcom.md):
 *
 *     #12           channel 12 of the codeplug, as numbered in channels.csv
 *     145.500       a frequency in MHz, with its point: simplex, FM
 *     433.4500 dmr  the same in another mode, core/channel_text.h
 *     Local net     any other text: the channel of that name, in any case
 */

#define TUNE_TARGET_SIZE CPS_STR_SIZE ///< Bytes of the text, with its NUL.

/**
 * @param text: the text, without spaces around it.
 * @return 0, or -EINVAL if it is empty, too long, or not a channel number
 * after '#'.
 */
int tuneTarget_check(const char *text);

/**
 * Make the channel to tune to. A name is looked for in the whole codeplug:
 * not from the rtx thread.
 *
 * @param text: the text.
 * @param power: for a frequency, mW.
 * @param channel: filled with the channel.
 * @param position: set to its position in the codeplug, from 0, or to -1 for
 * a frequency.
 * @return 0, -EINVAL as tuneTarget_check(), or -ENOENT without such a
 * channel.
 */
int tuneTarget_find(const char *text, const uint32_t power, channel_t *channel,
                    int32_t *position);

#ifdef __cplusplus
}
#endif

#endif // TUNE_TARGET_H

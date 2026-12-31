/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/channel_dir.h"
#include "rtx/rtx.h"

uint8_t channelDir_get(const channel_t *ch, const channel_t *stored)
{
    const freq_t rx = stored->rx_frequency;
    const freq_t tx = stored->tx_frequency;

    if (rx == tx)
        return CHANNEL_DIR_NORMAL;
    if ((ch->rx_frequency == rx) && (ch->tx_frequency == rx))
        return CHANNEL_DIR_DIRECT;
    if ((ch->rx_frequency == tx) && (ch->tx_frequency == rx))
        return CHANNEL_DIR_REVERSE;

    return CHANNEL_DIR_NORMAL;
}

int channelDir_set(channel_t *ch, const channel_t *stored, const uint8_t dir)
{
    const bool reverse = (dir == CHANNEL_DIR_REVERSE);

    if ((stored->rx_frequency == stored->tx_frequency)
        || (dir >= CHANNEL_DIR_NUM))
        return -EINVAL;

    ch->rx_frequency = reverse ? stored->tx_frequency : stored->rx_frequency;
    ch->tx_frequency = (dir == CHANNEL_DIR_NORMAL) ? stored->tx_frequency :
                                                     stored->rx_frequency;

    // The mode may have been changed since the channel was loaded
    if ((ch->mode != OPMODE_FM) || (stored->mode != OPMODE_FM))
        return 0;

    ch->fm = stored->fm;
    if (reverse) {
        ch->fm.rxToneEn = stored->fm.txToneEn;
        ch->fm.rxTone = stored->fm.txTone;
        ch->fm.rxToneType = stored->fm.txToneType;
        ch->fm.txToneEn = stored->fm.rxToneEn;
    }
    // Without one the TX tone stays: the main screen shows it for both
    if (reverse && (stored->fm.rxToneEn != 0)) {
        ch->fm.txTone = stored->fm.rxTone;
        ch->fm.txToneType = stored->fm.rxToneType;
    }

    return 0;
}

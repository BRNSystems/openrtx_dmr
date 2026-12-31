/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_CHANNEL_DIR

#include "core/channel_dir.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "ui/ui_default.h"

/**
 * What was set last: the mark needs no codeplug read at every drawing.
 */
static struct {
    freq_t rx;   ///< Frequencies of the channel then.
    freq_t tx;   ///< ...
    uint8_t dir; ///< enum channelDir.
} shown;

bool _ui_stepChannelDir(bool *sync_rtx)
{
    channel_t stored;
    int pos = state.channel_index;

    if (state.bank_enabled)
        pos = cps_readBankData(state.bank, state.channel_index);
    if ((pos < 0) || (cps_readChannel(&stored, (uint16_t)pos) < 0))
        return false;

    const uint8_t dir = (channelDir_get(&state.channel, &stored) + 1U)
                      % CHANNEL_DIR_NUM;
    if (channelDir_set(&state.channel, &stored, dir) < 0)
        return false;

    shown.rx = state.channel.rx_frequency;
    shown.tx = state.channel.tx_frequency;
    shown.dir = dir;
    *sync_rtx = true;
    return true;
}

const char *_ui_channelDirMark(const channel_t *ch)
{
    static const char *const marks[CHANNEL_DIR_NUM] = {
        [CHANNEL_DIR_NORMAL] = "",
        [CHANNEL_DIR_DIRECT] = "DIRECT",
        [CHANNEL_DIR_REVERSE] = "REVERSE",
    };
    const bool same = (shown.rx == ch->rx_frequency)
                   && (shown.tx == ch->tx_frequency);

    return marks[same ? shown.dir : CHANNEL_DIR_NORMAL];
}

#endif // CONFIG_CHANNEL_DIR

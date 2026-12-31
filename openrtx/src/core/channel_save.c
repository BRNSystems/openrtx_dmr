/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/channel_save.h"
#include "core/channel_text.h"
#include "core/cps_edit.h"
#include "core/dmr_call.h"
#include "core/state.h"
#include "core/tx_power.h"
#include "hwconfig.h"
#include "interfaces/cps_io.h"

#define SAME_NAME_MAX 99 ///< Highest number behind a name.
#define NUMBER_ROOM 3    ///< Characters it takes, with the space.

void channelSave_tuned(channel_t *channel)
{
    *channel = state.channel;
#ifdef CONFIG_MASTER_TX_POWER
    channel->power = tx_power_level_mw(state.settings.masterTxPowerLevel);
#endif
    if (rtx_isDmrMode(channel->mode))
        channel->dmr.dmr_timeslot = dmrCall_slot(channel);
}

void channelSave_name(channel_t *channel)
{
    const struct cpsField field = { .type = CPS_FIELD_FREQ };
    char base[CPS_STR_SIZE];

    cpsEdit_format(&field, channel->rx_frequency, base, sizeof(base));
    if (channel->mode != OPMODE_FM) {
        const char *mode = chtext_modeName(channel->mode);
        size_t len = strlen(base);

        base[len++] = ' ';
        while ((*mode != '\0') && (len < CPS_EDIT_NAME_MAX))
            base[len++] = (char)toupper((unsigned char)*mode++);
        base[len] = '\0';
    }

    memset(channel->name, 0, sizeof(channel->name));
    snprintf(channel->name, sizeof(channel->name), "%.*s", CPS_EDIT_NAME_MAX,
             base);
    for (unsigned int i = 2;
         (i <= SAME_NAME_MAX) && (cps_findChannel(channel->name) >= 0); i++)
        snprintf(channel->name, sizeof(channel->name), "%.*s %u",
                 CPS_EDIT_NAME_MAX - NUMBER_ROOM, base, i);
}

int channelSave_store(const channel_t *channel)
{
    const int slot = cpsEdit_freeSlot(CPS_KIND_CHANNEL);
    if (slot < 0)
        return slot;

    const int ret = cps_writeChannel(*channel, (uint16_t)slot);
    return (ret < 0) ? ret : slot;
}

int channelSave_addToZone(const uint16_t zone, const uint16_t position)
{
    bankHdr_t header;
    uint32_t *list = malloc(CPS_EDIT_ZONE_MAX * sizeof(*list));

    if (list == NULL)
        return -ENOMEM;

    int ret = cpsEdit_readZone(zone, &header, list, CPS_EDIT_ZONE_MAX);
    if (ret == 0) {
        uint16_t count = header.ch_count;

        ret = cpsEdit_listInsert(list, &count, CPS_EDIT_ZONE_MAX, count,
                                 position);
        header.ch_count = count;
    }
    if (ret == 0)
        ret = cps_writeBank(&header, list, zone);

    free(list);
    return ret;
}

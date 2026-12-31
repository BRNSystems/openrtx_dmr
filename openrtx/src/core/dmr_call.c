/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "core/dmr_call.h"
#include "core/utils.h"

/// Milliseconds of enum dmrReplyTime.
static const uint16_t replyMs[DMR_REPLY_NUM] = { 0, 3000, 5000, 10000, 20000 };

/**
 * The target typed in, and the channel it is for.
 */
static struct {
    struct dmrCallTarget target; ///< ID 0 for none.
    freq_t rxFrequency;          ///< Of the channel.
    uint16_t contact;            ///< Its contact.
} quick;

static uint8_t pendingTone; ///< enum dmrCallTone, one byte: no lock.

static long long replyTime(const uint8_t time)
{
    return replyMs[(time < DMR_REPLY_NUM) ? time : DMR_REPLY_OFF];
}

void dmrCall_heard(struct dmrReply *reply, const uint32_t src,
                   const uint32_t dst, const bool privateCall,
                   const uint32_t ownId, const uint8_t time,
                   const long long now)
{
    // A private call between others, heard with the filter off
    if (privateCall && (dst != ownId))
        return;

    const uint32_t id = privateCall ? src : dst;
    if ((id == 0) || (src == 0) || (replyTime(time) == 0))
        return;

    reply->target.id = id;
    reply->target.privateCall = privateCall;
    reply->until = now + replyTime(time);
}

void dmrCall_extend(struct dmrReply *reply, const uint8_t time,
                    const long long now)
{
    if (reply->until != 0)
        reply->until = now + replyTime(time);
}

bool dmrCall_replying(const struct dmrReply *reply, const long long now)
{
    return (reply->until != 0) && (now < reply->until);
}

bool dmrCall_admitted(const uint8_t admit, const bool call, const bool signal)
{
    switch (admit) {
        case DMR_ADMIT_NO_CALL:
            return !call;
        case DMR_ADMIT_NO_SIGNAL:
            return !call && !signal;
        default:
            return true;
    }
}

int dmrCall_setQuick(const channel_t *ch, const struct dmrCallTarget *target)
{
    if ((target->id == 0) || (target->id > DMR_CALL_ID_MAX))
        return -EINVAL;

    quick.target = *target;
    quick.rxFrequency = ch->rx_frequency;
    quick.contact = ch->dmr.contact_index;
    return 0;
}

void dmrCall_clearQuick(void)
{
    quick.target.id = 0;
}

bool dmrCall_getQuick(const channel_t *ch, struct dmrCallTarget *target)
{
    if (quick.target.id == 0)
        return false;

    if ((quick.rxFrequency != ch->rx_frequency)
        || (quick.contact != ch->dmr.contact_index))
        return false;

    *target = quick.target;
    return true;
}

uint8_t dmrCall_slot(const channel_t *ch)
{
    struct dmrCallTarget target;

    if (dmrCall_getQuick(ch, &target) && (target.timeslot != 0))
        return target.timeslot;

    return (ch->dmr.dmr_timeslot == 2) ? 2 : 1;
}

void dmrCall_clearSlot(void)
{
    quick.target.timeslot = 0;
}

void dmrCall_postTone(const uint8_t tone, const uint8_t tones)
{
    if ((tones == DMR_TONES_ALL)
        || ((tones == DMR_TONES_RX) && (tone != DMR_CALL_TONE_PERMIT)))
        pendingTone = tone;
}

uint8_t dmrCall_takeTone(void)
{
    const uint8_t tone = pendingTone;

    if (tone != DMR_CALL_TONE_NONE)
        pendingTone = DMR_CALL_TONE_NONE;

    return tone;
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_CALL_H
#define DMR_CALL_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Whom a DMR voice call goes to, and when it may start
 * (docs/specs/dmr-calls.md): the station heard last for a few seconds, else
 * the target typed in for the channel in use, else the channel's contact.
 */

#define DMR_CALL_ID_MAX 0xFFFFFFU ///< Highest talkgroup or ID, all stations.

/**
 * How long PTT answers the call heard last, setting dmr_reply.
 */
enum dmrReplyTime {
    DMR_REPLY_OFF = 0, ///< It never does.
    DMR_REPLY_3S,      ///< 3 seconds.
    DMR_REPLY_5S,      ///< 5 seconds.
    DMR_REPLY_10S,     ///< 10 seconds.
    DMR_REPLY_20S,     ///< 20 seconds.
    DMR_REPLY_NUM,     ///< Number of choices, not a choice.
};

/**
 * When PTT may start a call, setting dmr_admit.
 */
enum dmrAdmit {
    DMR_ADMIT_ALWAYS = 0, ///< Always.
    DMR_ADMIT_NO_CALL,    ///< Not during a call heard on the timeslot.
    DMR_ADMIT_NO_SIGNAL,  ///< Not on a DMR signal, nor any above squelch.
    DMR_ADMIT_NUM,        ///< Number of choices, not a choice.
};

/**
 * Tones of the DMR modes, setting dmr_tones.
 */
enum dmrTones {
    DMR_TONES_OFF = 0, ///< None.
    DMR_TONES_RX,      ///< End of a call heard, call refused.
    DMR_TONES_ALL,     ///< And when the transmission starts.
    DMR_TONES_NUM,     ///< Number of choices, not a choice.
};

/**
 * What a tone tells.
 */
enum dmrCallTone {
    DMR_CALL_TONE_NONE = 0, ///< Nothing.
    DMR_CALL_TONE_PERMIT,   ///< On the air: talk.
    DMR_CALL_TONE_DENIED,   ///< Refused, the channel is in use.
    DMR_CALL_TONE_END,      ///< The call heard is over.
};

/**
 * Where a target comes from.
 */
enum dmrTargetKind {
    DMR_TARGET_CONTACT = 0, ///< The contact of the channel.
    DMR_TARGET_QUICK,       ///< Typed in.
    DMR_TARGET_REPLY,       ///< The call heard last.
};

/**
 * Whom a call goes to.
 */
struct dmrCallTarget {
    uint32_t id;      ///< Talkgroup or DMR ID.
    bool privateCall; ///< To a single station.
    uint8_t timeslot; ///< 1 or 2, 0 for that of the channel.
};

/**
 * The call heard last, to answer it.
 */
struct dmrReply {
    long long until;             ///< Tick when it is too late, 0 for none.
    struct dmrCallTarget target; ///< Whom the answer goes to.
};

/**
 * Note a call, during it: a private call to us is answered to its caller, a
 * group call to its talkgroup.
 *
 * @param reply: the call heard last.
 * @param src: its caller.
 * @param dst: its destination.
 * @param privateCall: true for a private call.
 * @param ownId: our DMR ID.
 * @param time: enum dmrReplyTime.
 * @param now: the tick.
 */
void dmrCall_heard(struct dmrReply *reply, const uint32_t src,
                   const uint32_t dst, const bool privateCall,
                   const uint32_t ownId, const uint8_t time,
                   const long long now);

/**
 * Begin the time to answer again, at the end of our own answer.
 */
void dmrCall_extend(struct dmrReply *reply, const uint8_t time,
                    const long long now);

/**
 * @return true if PTT now answers the call heard last.
 */
bool dmrCall_replying(const struct dmrReply *reply, const long long now);

/**
 * @param admit: enum dmrAdmit.
 * @param call: a voice call is being received.
 * @param signal: a DMR signal, or any above the squelch, is received.
 * @return true if a call may start.
 */
bool dmrCall_admitted(const uint8_t admit, const bool call, const bool signal);

/**
 * Set the target of the channel in use. It is used on that receive frequency
 * with that contact only, and forgotten when another is set. Under
 * state_mutex, as dmrCall_clearQuick(), and followed by a new configuration.
 *
 * @param ch: the channel in use.
 * @param target: whom to call.
 * @return 0, or -EINVAL for ID 0 or one past DMR_CALL_ID_MAX.
 */
int dmrCall_setQuick(const channel_t *ch, const struct dmrCallTarget *target);

/**
 * Go back to the contact of the channel.
 */
void dmrCall_clearQuick(void);

/**
 * Get the target set for a channel. Dual watch also asks for the other side's.
 *
 * @param ch: the channel.
 * @param target: filled with it.
 * @return true if there is one.
 */
bool dmrCall_getQuick(const channel_t *ch, struct dmrCallTarget *target);

/**
 * @param ch: a DMR channel.
 * @return the timeslot to use on it, 1 or 2: that of the target set for it, if
 * it has one, else that of the channel.
 */
uint8_t dmrCall_slot(const channel_t *ch);

/**
 * Forget the timeslot of the target set: that of the channel was changed.
 */
void dmrCall_clearSlot(void);

/**
 * Ask for a tone, from the rtx thread.
 *
 * @param tone: enum dmrCallTone.
 * @param tones: enum dmrTones, which are wanted.
 */
void dmrCall_postTone(const uint8_t tone, const uint8_t tones);

/**
 * Take the tone asked for last, from the UI thread, which plays it.
 *
 * @return enum dmrCallTone.
 */
uint8_t dmrCall_takeTone(void);

#ifdef __cplusplus
}
#endif

#endif // DMR_CALL_H

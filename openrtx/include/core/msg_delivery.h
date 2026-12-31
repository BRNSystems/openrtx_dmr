/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSG_DELIVERY_H
#define MSG_DELIVERY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Follows a text message sent until its recipient acknowledges it: when to
 * send it again and when to give up, docs/specs/message-delivery.md. Knows
 * neither the mode nor the text. rtx thread, getTick() times.
 */

/**
 * How often a message is sent again, setting msg_repeat.
 */
enum msgRepeat {
    MSG_REPEAT_OFF = 0, ///< Sent once.
    MSG_REPEAT_2,       ///< Two repeats.
    MSG_REPEAT_3,       ///< Three.
    MSG_REPEAT_5,       ///< Five.
    MSG_REPEAT_NUM,     ///< Number of choices, not a choice.
};

/**
 * Result of msgDelivery_poll().
 */
enum msgDeliveryPoll {
    MSG_DELIVERY_IDLE = 0, ///< Nothing changed.
    MSG_DELIVERY_OVER,     ///< No answer came: told once.
};

/**
 * A message followed, all zero for none.
 */
struct msgDelivery {
    long long at;    ///< When it was sent last.
    uint8_t tag;     ///< The message, 0 for none.
    uint8_t repeats; ///< Repeats left.
    uint8_t sent;    ///< Times sent.
    bool waiting;    ///< Sent, the answer is awaited.
    bool due;        ///< It is to be sent again.
    bool confirmed;  ///< The acknowledgement came.
};

/**
 * Follow a new message, instead of the one before.
 *
 * @param d: the delivery.
 * @param tag: the message, 0 to follow none.
 * @param repeat: enum msgRepeat.
 */
void msgDelivery_start(struct msgDelivery *d, const uint8_t tag,
                       const uint8_t repeat);

/**
 * The message went out, for the first time or again.
 *
 * @param d: the delivery.
 * @param now: getTick().
 */
void msgDelivery_sent(struct msgDelivery *d, const long long now);

/**
 * Let time pass: sets due when the message is to be sent again. One that
 * cannot be sent for MSG_DELIVERY_BLOCKED_MS is given up.
 *
 * @param d: the delivery.
 * @param now: getTick().
 * @return enum msgDeliveryPoll.
 */
enum msgDeliveryPoll msgDelivery_poll(struct msgDelivery *d,
                                      const long long now);

/**
 * The acknowledgement came. One that comes after it was given up counts too.
 *
 * @param d: the delivery.
 * @return true the first time for a message followed.
 */
bool msgDelivery_confirm(struct msgDelivery *d);

/**
 * Do not send it again, but still take its acknowledgement.
 *
 * @param d: the delivery.
 */
void msgDelivery_stop(struct msgDelivery *d);

/// A repeat waits this long for a free channel.
#define MSG_DELIVERY_BLOCKED_MS 120000

#ifdef __cplusplus
}
#endif

#endif // MSG_DELIVERY_H

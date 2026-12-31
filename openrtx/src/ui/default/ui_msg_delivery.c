/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SMS_HISTORY

#include "core/state.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

/*
 * What became of the message sent last, docs/specs/message-delivery.md: the
 * OpMode knows it by its tag, the inbox by its slot.
 */

/// The message followed.
static struct {
    uint16_t slot;    ///< Where it is stored, with stored.
    uint8_t tag;      ///< Its tag, 0 before the first.
    uint8_t delivery; ///< enum sms_delivery, not yet stored, or 0.
    bool stored;      ///< It is in the history.
} followed;

void _ui_msgFollow(struct sms_history_entry *sent)
{
    // The other formats and modes have no acknowledgements
    if ((sent->transport != SMS_TRANSPORT_DMR)
        && (sent->transport != SMS_TRANSPORT_APRS))
        return;

    followed.tag = (followed.tag == UINT8_MAX) ? 1U : (followed.tag + 1U);
    followed.delivery = SMS_DELIVERY_SENT;
    followed.stored = false;
    sent->tag = followed.tag;
    state.smsTag = followed.tag;
}

void _ui_msgStored(const struct sms_history_entry *entry)
{
    if ((entry->tag == 0U) || (entry->tag != followed.tag))
        return;

    followed.slot = sms_history_default_last();
    followed.stored = true;
}

void _ui_msgDelivery(const rtxStatus_t *status)
{
    static uint8_t seenTag;
    static uint8_t seen;

    if ((status->smsDeliveryTag == seenTag) && (status->smsDelivery == seen))
        return;

    seenTag = status->smsDeliveryTag;
    seen = status->smsDelivery;
    if ((seenTag != 0U) && (seenTag == followed.tag))
        followed.delivery = seen;
}

void _ui_msgDeliveryStore(ui_state_t *ui_state)
{
    if ((followed.delivery == SMS_DELIVERY_SENT) || !followed.stored)
        return;

    sms_history_default_set_delivery(followed.slot, followed.delivery);
    for (uint8_t i = 0U; i < ui_state->sms_history_count; i++) {
        struct sms_history_entry *row = &ui_state->sms_history[i];
        if ((row->slot == followed.slot) && (row->flags & SMS_HISTORY_SENT))
            row->delivery = followed.delivery;
    }
    followed.delivery = SMS_DELIVERY_SENT;
}

const char *_ui_msgMark(const struct sms_history_entry *entry)
{
    if ((entry->flags & SMS_HISTORY_SENT) == 0U)
        return "";

    switch (entry->delivery) {
        case SMS_DELIVERY_CONFIRMED:
            return "+";
        case SMS_DELIVERY_NO_ANSWER:
            return "!";
        default:
            return ">";
    }
}

const char *_ui_msgDeliveryName(const struct sms_history_entry *entry)
{
    // Not in the string table: no voice prompt has them
    switch (entry->delivery) {
        case SMS_DELIVERY_CONFIRMED:
            return "Confirmed";
        case SMS_DELIVERY_NO_ANSWER:
            return "No answer";
        default:
            return "";
    }
}

#endif // CONFIG_SMS_HISTORY

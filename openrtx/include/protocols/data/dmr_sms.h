/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_SMS_H
#define DMR_SMS_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR text messages, in the format of the Motorola Text Messaging Service
 * (TMS) that BrandMeister and most DMR radios exchange: a UDP datagram to
 * port 4007 in an IPv4 packet, radio N being address 12.N, carried as a DMR
 * data packet (protocols/data/dmr_data.h). The text is UTF-16LE on air;
 * messages here are ASCII, other characters received become '?'.
 */

#define DMR_SMS_TEXT_MAX 64 ///< Longest message, in characters.

/**
 * A text message.
 */
struct dmrSmsMessage {
    uint32_t src;                    ///< Source DMR ID.
    uint32_t dst;                    ///< Destination DMR ID.
    uint8_t seq;                     ///< TMS sequence number, 0 - 127.
    bool ackRequested;               ///< The sender wants a TMS ack.
    bool ack;                        ///< An ack of message seq, no text.
    char text[DMR_SMS_TEXT_MAX + 1]; ///< NUL terminated.
};

/**
 * Build the data packet of a text message.
 *
 * @param msg: message to send; ackRequested and ack are honoured, so this
 * also builds a TMS ack of message seq (text ignored).
 * @param pkt: destination packet.
 * @return 0 on success, -EINVAL for an empty or too long text, or IDs out of
 * the 24 bit range.
 */
int dmrSms_encode(const struct dmrSmsMessage *msg, struct dmrDataPacket *pkt);

/**
 * Read a text message or ack from a received data packet.
 *
 * @param pkt: received packet.
 * @param msg: filled with the message.
 * @return true if the packet is a TMS text message or ack.
 */
bool dmrSms_decode(const struct dmrDataPacket *pkt, struct dmrSmsMessage *msg);

#ifdef __cplusplus
}
#endif

#endif // DMR_SMS_H

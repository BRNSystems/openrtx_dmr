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
 * DMR text messages, carried as DMR data packets (protocols/data/dmr_data.h)
 * in the formats radios and BrandMeister exchange: UDP datagrams in IPv4
 * packets, radio N being address 12.N, or defined short data. Messages here
 * are ASCII; other characters received become '?'. Messages are received in
 * any of the formats, and sent in the one the message gives.
 */

#define DMR_SMS_TEXT_MAX 64 ///< Longest message, in characters.

/**
 * Formats of text messages.
 */
enum dmrSmsFormat {
    DMR_SMS_TMS = 0,      ///< Motorola TMS, UDP port 4007: M-SMS.
    DMR_SMS_DMR_STANDARD, ///< AnyTone DMR Standard, UDP port 5016.
    DMR_SMS_ETSI_IP,      ///< ETSI IP text, UDP port 5016, UTF-16BE.
    DMR_SMS_HYTERA,       ///< Hytera, defined short data: H-SMS.
    DMR_SMS_DEFINED,      ///< ETSI defined short data, sent ISO 8859-1.
    DMR_SMS_FORMAT_COUNT,
};

/**
 * A text message.
 */
struct dmrSmsMessage {
    uint32_t src;                    ///< Source DMR ID.
    uint32_t dst;                    ///< Destination DMR ID.
    uint8_t format;                  ///< enum dmrSmsFormat.
    uint8_t seq;                     ///< TMS sequence number, 0 - 127.
    bool ackRequested;               ///< The sender wants a TMS ack.
    bool ack;                        ///< An ack of message seq, no text.
    char text[DMR_SMS_TEXT_MAX + 1]; ///< NUL terminated.
};

/**
 * Build the data packet of a text message.
 *
 * @param msg: message to send, in its format; ackRequested and ack are
 * honoured in TMS, so this also builds a TMS ack of message seq (text
 * ignored).
 * @param pkt: destination packet.
 * @return 0 on success, -EINVAL for an empty or too long text, IDs out of
 * the 24 bit range, an unknown format or an ack in a format other than TMS.
 */
int dmrSms_encode(const struct dmrSmsMessage *msg, struct dmrDataPacket *pkt);

/**
 * Read a text message or ack from a received data packet.
 *
 * @param pkt: received packet.
 * @param msg: filled with the message and its format; seq, ack and
 * ackRequested are only ever set in TMS.
 * @return true if the packet is a text message, in any of the formats, or a
 * TMS ack.
 */
bool dmrSms_decode(const struct dmrDataPacket *pkt, struct dmrSmsMessage *msg);

#ifdef __cplusplus
}
#endif

#endif // DMR_SMS_H

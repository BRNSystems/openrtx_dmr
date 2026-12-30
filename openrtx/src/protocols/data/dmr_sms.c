/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * TMS PDU layout, checked against the test vectors of tests/unit/dmr_sms.cpp:
 * as decoded by ok-dmrlib
 *   (https://github.com/OK-DMR/ok-dmrlib, motorola/text_messaging_service.py)
 *   and DSD-FME (https://github.com/lwvmobile/dsd-fme, src/dmr_pdu.c).
 *
 * The other formats, as dmrgo reads and builds them
 * (https://github.com/USA-RedDragon/dmrgo, v2/sms/sms.go, v2/sms/formats.go,
 * v2/shortdata/hytera.go) and the hbnet notes on AnyTone radios
 * (https://github.com/kf7eel/hbnet/wiki/SMS-GPS-Data-Formats):
 *   DMR Standard, as AnyTone radios send it: UDP port 5016, 00 0D 00 0A,
 *   then UTF-16LE and a NUL character;
 *   ETSI IP text (ETSI TS 102 361-3 5.7.1): UDP port 5016, UTF-16BE;
 *   Hytera, as AnyTone radios send it in H-SMS mode: defined short data, DD
 *   format BCD, a 16-bit field of unknown use, UTF-16LE and a NUL;
 *   ETSI defined short data text: the coding in the DD format of the header.
 */

#include "protocols/data/dmr_sms.h"
#include "protocols/data/dmr_udp.h"
#include <errno.h>
#include <string.h>

#define MAX_ID 0xFFFFFF
#define TMS_PORT 4007
#define TMS_HEADER_BYTES 6   ///< Length, first header, address, sequence.
#define ETSI_TEXT_PORT 5016
#define HYTERA_FIELD_BYTES 2 ///< Before the text, of unknown use.

/* Prefix of DMR Standard texts: CR LF in UTF-16BE */
static const uint8_t DMR_STANDARD_PREFIX[] = { 0x00, 0x0D, 0x00, 0x0A };

/* TMS first header: more headers, ack requested, reserved, control, type */
enum tmsHeader {
    TMS_TEXT = 0xA0,         ///< Simple text message.
    TMS_TEXT_ACK_REQ = 0xE0, ///< Simple text message, ack requested.
    TMS_ACK = 0x9F,          ///< Acknowledgement of a message.
    TMS_MORE = 0x80,         ///< Another header octet follows.
    TMS_ACK_REQ = 0x40,
    TMS_CONTROL = 0x10,
    TMS_TYPE_MASK = 0x0F,
    TMS_TYPE_ACK = 0x0F,
    TMS_ENCODING_UCS2_LE = 0x04,
    TMS_ENCODING_MASK = 0x1F,
};

static void put16(uint8_t *dst, const uint16_t value)
{
    dst[0] = (value >> 8) & 0xFF;
    dst[1] = value & 0xFF;
}

static uint16_t get16(const uint8_t *src)
{
    return (src[0] << 8) | src[1];
}

/*
 * ASCII, the character set of messages here: anything else becomes '?'.
 */
static char toAscii(const uint16_t c)
{
    return ((c >= 0x20) && (c < 0x7F)) ? (char)c : '?';
}

/*
 * Line breaks before a text: TMS texts of Motorola and TYT radios start
 * with CR LF.
 */
static bool leadingBreak(const size_t n, const uint16_t c)
{
    return (n == 0) && ((c == '\r') || (c == '\n'));
}

/*
 * A text in UTF-16: returns its size.
 */
static size_t putUtf16(const char *text, const bool bigEndian, uint8_t *out)
{
    size_t len = 0;

    for (size_t i = 0; text[i] != '\0'; i++) {
        uint8_t c = (uint8_t)toAscii((uint8_t)text[i]);
        out[len++] = bigEndian ? 0x00 : c;
        out[len++] = bigEndian ? c : 0x00;
    }

    return len;
}

/*
 * UTF-16 text, to ASCII: stops at a NUL character, the padding of some
 * radios.
 */
static void getUtf16(const uint8_t *text, const size_t len,
                     const bool bigEndian, char *out)
{
    size_t n = 0;

    for (size_t i = 0; ((i + 1) < len) && (n < DMR_SMS_TEXT_MAX); i += 2) {
        uint16_t c = bigEndian ? get16(text + i) :
                                 (uint16_t)(text[i] | (text[i + 1] << 8));
        if (c == 0)
            break;

        if (leadingBreak(n, c) == false)
            out[n++] = toAscii(c);
    }

    out[n] = '\0';
}

/*
 * Text of one octet per character, ISO 8859 or UTF-8, to ASCII.
 */
static void getOctets(const uint8_t *text, const size_t len, char *out)
{
    size_t n = 0;

    for (size_t i = 0; (i < len) && (n < DMR_SMS_TEXT_MAX); i++) {
        if (text[i] == 0)
            break;

        if (leadingBreak(n, text[i]) == false)
            out[n++] = toAscii(text[i]);
    }

    out[n] = '\0';
}

/*
 * TMS PDU, from its length field: returns its size.
 */
static size_t buildTms(const struct dmrSmsMessage *msg, uint8_t *tms)
{
    size_t len = 2;
    uint8_t first = msg->ackRequested ? TMS_TEXT_ACK_REQ : TMS_TEXT;
    uint8_t encoding = TMS_ENCODING_UCS2_LE;

    if (msg->ack) {
        first = TMS_ACK;
        encoding = 0;
    }

    tms[len++] = first;
    tms[len++] = 0; // No address
    tms[len++] = TMS_MORE | (msg->seq & 0x1F);
    tms[len++] = ((msg->seq >> 5) & 0x03) << 5 | encoding;

    if (msg->ack == false)
        len += putUtf16(msg->text, false, tms + len);

    put16(tms, len - 2);
    return len;
}

/*
 * Defined short data packet of a text.
 */
static void wrapDefined(const struct dmrSmsMessage *msg,
                        struct dmrDataPacket *pkt, const uint8_t dd,
                        const size_t len)
{
    pkt->src = msg->src;
    pkt->dst = msg->dst;
    pkt->sap = DMR_SAP_SHORT_DATA;
    pkt->group = false;
    pkt->format = DMR_DATA_DEFINED;
    pkt->dd = dd;
    pkt->rate = DMR_DATA_RATE12;
    pkt->len = len;
}

static void encodeText(const struct dmrSmsMessage *msg,
                       struct dmrDataPacket *pkt)
{
    uint8_t *udp = pkt->data + DMR_UDP_HEADER_BYTES;
    size_t len = 0;

    switch (msg->format) {
        case DMR_SMS_DMR_STANDARD:
            memcpy(udp, DMR_STANDARD_PREFIX, sizeof(DMR_STANDARD_PREFIX));
            len = sizeof(DMR_STANDARD_PREFIX);
            len += putUtf16(msg->text, false, udp + len);
            udp[len++] = 0x00; // NUL character
            udp[len++] = 0x00;
            dmrUdp_wrap(pkt, len, msg->src, msg->dst, ETSI_TEXT_PORT, msg->seq);
            break;

        case DMR_SMS_ETSI_IP:
            len = putUtf16(msg->text, true, udp);
            dmrUdp_wrap(pkt, len, msg->src, msg->dst, ETSI_TEXT_PORT, msg->seq);
            break;

        case DMR_SMS_HYTERA:
            memset(pkt->data, 0x00, HYTERA_FIELD_BYTES);
            len = HYTERA_FIELD_BYTES;
            len += putUtf16(msg->text, false, pkt->data + len);
            pkt->data[len++] = 0x00; // NUL character
            pkt->data[len++] = 0x00;
            wrapDefined(msg, pkt, DMR_DD_BCD, len);
            break;

        case DMR_SMS_DEFINED:
            len = strlen(msg->text);
            for (size_t i = 0; i < len; i++)
                pkt->data[i] = (uint8_t)toAscii((uint8_t)msg->text[i]);
            wrapDefined(msg, pkt, DMR_DD_ISO8859_1, len);
            break;

        default:
            len = buildTms(msg, udp);
            dmrUdp_wrap(pkt, len, msg->src, msg->dst, TMS_PORT, msg->seq);
            break;
    }
}

int dmrSms_encode(const struct dmrSmsMessage *msg, struct dmrDataPacket *pkt)
{
    size_t textLen = strnlen(msg->text, sizeof(msg->text));
    bool textOk = (textLen > 0) && (textLen <= DMR_SMS_TEXT_MAX);

    if (((textOk == false) && (msg->ack == false)) || (msg->src == 0)
        || (msg->src > MAX_ID) || (msg->dst == 0) || (msg->dst > MAX_ID)
        || (msg->format >= DMR_SMS_FORMAT_COUNT))
        return -EINVAL;

    // Only TMS has acks
    if (msg->ack && (msg->format != DMR_SMS_TMS))
        return -EINVAL;

    encodeText(msg, pkt);
    return 0;
}

/*
 * The TMS PDU of a UDP datagram to the TMS port.
 */
static bool decodeTms(const uint8_t *tms, size_t tmsEnd,
                      struct dmrSmsMessage *msg)
{
    uint8_t first = tms[2];
    size_t pos = 4 + tms[3]; // After the address
    uint8_t type = first & TMS_TYPE_MASK;
    bool control = (first & TMS_CONTROL) != 0;
    if (control && (type != TMS_TYPE_ACK))
        return false; // Service availability

    msg->seq = 0;
    if ((first & TMS_MORE) && (pos < tmsEnd)) {
        msg->seq = tms[pos] & 0x1F;
        bool more = (tms[pos] & TMS_MORE) != 0;
        pos++;
        if (more && (pos < tmsEnd)) {
            msg->seq |= tms[pos] & 0x60;
            pos++;
        }
    }

    msg->ack = control;
    msg->ackRequested = (control == false) && ((first & TMS_ACK_REQ) != 0);
    msg->text[0] = '\0';
    if (control == false)
        getUtf16(tms + pos, (pos < tmsEnd) ? (tmsEnd - pos) : 0, false,
                 msg->text);

    return control || (msg->text[0] != '\0');
}

/*
 * A TMS message or ack, from the UDP payload to the TMS port.
 */
static bool decodeTmsPayload(const uint8_t *tms, const size_t len,
                             struct dmrSmsMessage *msg)
{
    if (len < TMS_HEADER_BYTES)
        return false;

    size_t tmsEnd = 2 + get16(tms);
    if (tmsEnd > len)
        tmsEnd = len;

    msg->format = DMR_SMS_TMS;
    return decodeTms(tms, tmsEnd, msg);
}

/*
 * A text to the ETSI text port: DMR Standard when it has its prefix, ETSI
 * IP text otherwise.
 */
static bool decodeEtsiPayload(const uint8_t *data, const size_t len,
                              struct dmrSmsMessage *msg)
{
    bool prefix =
        (len >= sizeof(DMR_STANDARD_PREFIX))
        && (memcmp(data, DMR_STANDARD_PREFIX, sizeof(DMR_STANDARD_PREFIX))
            == 0);

    if (prefix) {
        msg->format = DMR_SMS_DMR_STANDARD;
        getUtf16(data + sizeof(DMR_STANDARD_PREFIX),
                 len - sizeof(DMR_STANDARD_PREFIX), false, msg->text);
    } else {
        msg->format = DMR_SMS_ETSI_IP;
        getUtf16(data, len, true, msg->text);
    }

    return msg->text[0] != '\0';
}

/*
 * The Hytera layout: an even length, the field, at least one character,
 * a NUL character and only zeros after it.
 */
static bool hyteraLayout(const uint8_t *data, const size_t len)
{
    size_t first = HYTERA_FIELD_BYTES;

    if ((len < (first + 4)) || ((len % 2) != 0)
        || ((data[first] == 0) && (data[first + 1] == 0)))
        return false;

    for (size_t i = first; i < len; i += 2) {
        if ((data[i] != 0) || (data[i + 1] != 0))
            continue;

        for (size_t j = i + 2; j < len; j++) {
            if (data[j] != 0)
                return false;
        }
        return true;
    }

    return false;
}

/*
 * A text in defined short data: Hytera, or the coding of its DD format.
 */
static bool decodeDefined(const struct dmrDataPacket *pkt,
                          struct dmrSmsMessage *msg)
{
    const uint8_t *data = pkt->data;
    size_t len = pkt->len;

    msg->format = DMR_SMS_DEFINED;
    switch (pkt->dd) {
        case DMR_DD_BCD:
            if (hyteraLayout(data, len) == false)
                return false;
            msg->format = DMR_SMS_HYTERA;
            getUtf16(data + HYTERA_FIELD_BYTES, len - HYTERA_FIELD_BYTES, false,
                     msg->text);
            break;
        case DMR_DD_UTF16LE:
            getUtf16(data, len, false, msg->text);
            break;
        case DMR_DD_UTF16:
        case DMR_DD_UTF16BE:
            getUtf16(data, len, true, msg->text);
            break;
        case DMR_DD_UTF8:
            getOctets(data, len, msg->text);
            break;
        default:
            // The ISO 8859 parts, 8-bit characters
            if ((pkt->dd < DMR_DD_ISO8859_1) || (pkt->dd >= DMR_DD_UTF8))
                return false;
            getOctets(data, len, msg->text);
            break;
    }

    return msg->text[0] != '\0';
}

bool dmrSms_decode(const struct dmrDataPacket *pkt, struct dmrSmsMessage *msg)
{
    const uint8_t *payload;
    uint16_t port;
    size_t len;

    msg->src = pkt->src;
    msg->dst = pkt->dst;
    msg->seq = 0;
    msg->ack = false;
    msg->ackRequested = false;
    msg->text[0] = '\0';

    if (pkt->format == DMR_DATA_DEFINED)
        return decodeDefined(pkt, msg);

    if (dmrUdp_unwrap(pkt, &port, &payload, &len) == false)
        return false;

    if (port == TMS_PORT)
        return decodeTmsPayload(payload, len, msg);
    if (port == ETSI_TEXT_PORT)
        return decodeEtsiPayload(payload, len, msg);

    return false;
}

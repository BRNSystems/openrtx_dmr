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
 */

#include "protocols/data/dmr_sms.h"
#include <errno.h>
#include <string.h>

#define MAX_ID 0xFFFFFF

#define IPV4_HEADER_BYTES 20
#define UDP_HEADER_BYTES 8
#define IP_TTL 64
#define MOTOROLA_RADIO_NET 12 ///< Radio N has IPv4 address 12.N.
#define TMS_PORT 4007
#define TMS_HEADER_BYTES 6    ///< Length, first header, address, sequence.

/* IPv4 fields */
enum ipField {
    IPV4_VERSION_IHL = 0x45, ///< Version 4, 20-byte header.
    IP_PROTO_UDP = 17,
};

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

static void put24(uint8_t *dst, const uint32_t value)
{
    dst[0] = (value >> 16) & 0xFF;
    dst[1] = (value >> 8) & 0xFF;
    dst[2] = value & 0xFF;
}

static void putIpAddress(uint8_t *dst, const uint32_t id)
{
    dst[0] = MOTOROLA_RADIO_NET;
    put24(dst + 1, id);
}

/*
 * One's complement sum of 16-bit words, RFC 1071, carried on from sum.
 */
static uint32_t inetSum(uint32_t sum, const uint8_t *data, const size_t len)
{
    for (size_t i = 0; i < len; i += 2) {
        uint16_t word = data[i] << 8;
        if ((i + 1) < len)
            word |= data[i + 1];
        sum += word;
    }

    return sum;
}

static uint16_t inetFold(uint32_t sum)
{
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);

    return ~sum & 0xFFFF;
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

    if (msg->ack == false) {
        for (size_t i = 0; msg->text[i] != '\0'; i++) {
            uint8_t c = (uint8_t)msg->text[i];
            tms[len++] = (c < 0x80) ? c : '?';
            tms[len++] = 0x00;
        }
    }

    put16(tms, len - 2);
    return len;
}

/*
 * IPv4 and UDP headers in front of a TMS PDU of tmsLen bytes.
 */
static void buildIpUdp(const struct dmrSmsMessage *msg, uint8_t *pkt,
                       const size_t tmsLen)
{
    uint8_t *ip = pkt;
    uint8_t *udp = pkt + IPV4_HEADER_BYTES;
    uint16_t udpLen = UDP_HEADER_BYTES + tmsLen;

    memset(pkt, 0x00, IPV4_HEADER_BYTES + UDP_HEADER_BYTES);
    ip[0] = IPV4_VERSION_IHL;
    put16(ip + 2, IPV4_HEADER_BYTES + udpLen);
    put16(ip + 4, msg->seq); // Identification
    ip[8] = IP_TTL;
    ip[9] = IP_PROTO_UDP;
    putIpAddress(ip + 12, msg->src);
    putIpAddress(ip + 16, msg->dst);
    put16(ip + 10, inetFold(inetSum(0, ip, IPV4_HEADER_BYTES)));

    put16(udp, TMS_PORT);
    put16(udp + 2, TMS_PORT);
    put16(udp + 4, udpLen);

    // UDP checksum over the pseudo header, the UDP header and the data
    uint8_t pseudo[12];
    memcpy(pseudo, ip + 12, 8);
    pseudo[8] = 0;
    pseudo[9] = IP_PROTO_UDP;
    put16(pseudo + 10, udpLen);

    uint16_t sum =
        inetFold(inetSum(inetSum(0, pseudo, sizeof(pseudo)), udp, udpLen));
    put16(udp + 6, (sum == 0) ? 0xFFFF : sum);
}

int dmrSms_encode(const struct dmrSmsMessage *msg, struct dmrDataPacket *pkt)
{
    size_t textLen = strnlen(msg->text, sizeof(msg->text));
    bool textOk = (textLen > 0) && (textLen <= DMR_SMS_TEXT_MAX);

    if (((textOk == false) && (msg->ack == false)) || (msg->src == 0)
        || (msg->src > MAX_ID) || (msg->dst == 0) || (msg->dst > MAX_ID))
        return -EINVAL;

    uint8_t *tms = pkt->data + IPV4_HEADER_BYTES + UDP_HEADER_BYTES;
    size_t tmsLen = buildTms(msg, tms);
    buildIpUdp(msg, pkt->data, tmsLen);

    pkt->src = msg->src;
    pkt->dst = msg->dst;
    pkt->sap = DMR_SAP_IP;
    pkt->group = false;
    pkt->len = IPV4_HEADER_BYTES + UDP_HEADER_BYTES + tmsLen;
    return 0;
}

/*
 * UTF-16LE text, to ASCII: stops at a NUL character, the padding of some
 * radios.
 */
static void rxText(const uint8_t *text, const size_t len, char *out)
{
    size_t n = 0;

    for (size_t i = 0; ((i + 1) < len) && (n < DMR_SMS_TEXT_MAX); i += 2) {
        uint16_t c = text[i] | (text[i + 1] << 8);
        if (c == 0)
            break;

        out[n++] = ((c >= 0x20) && (c < 0x7F)) ? c : '?';
    }

    out[n] = '\0';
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
        rxText(tms + pos, (pos < tmsEnd) ? (tmsEnd - pos) : 0, msg->text);

    return control || (msg->text[0] != '\0');
}

bool dmrSms_decode(const struct dmrDataPacket *pkt, struct dmrSmsMessage *msg)
{
    const uint8_t *ip = pkt->data;
    size_t len = pkt->len;

    if ((pkt->sap != DMR_SAP_IP)
        || (len < (IPV4_HEADER_BYTES + UDP_HEADER_BYTES + TMS_HEADER_BYTES))
        || ((ip[0] >> 4) != 4) || (ip[9] != IP_PROTO_UDP))
        return false;

    size_t ipLen = (ip[0] & 0x0F) * 4;
    size_t total = get16(ip + 2);
    if ((ipLen < IPV4_HEADER_BYTES) || (total > len)
        || (total < (ipLen + UDP_HEADER_BYTES + TMS_HEADER_BYTES)))
        return false;

    const uint8_t *udp = ip + ipLen;
    if (get16(udp + 2) != TMS_PORT)
        return false;

    const uint8_t *tms = udp + UDP_HEADER_BYTES;
    size_t tmsEnd = 2 + get16(tms);
    size_t tmsMax = total - ipLen - UDP_HEADER_BYTES;
    if (tmsEnd > tmsMax)
        tmsEnd = tmsMax;

    msg->src = pkt->src;
    msg->dst = pkt->dst;
    return decodeTms(tms, tmsEnd, msg);
}

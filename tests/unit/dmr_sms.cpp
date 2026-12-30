/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/crc.h"
#include "protocols/data/dmr_data.h"
#include "protocols/data/dmr_sms.h"
#include "protocols/data/dmr_udp.h"

/*
 * Captured traffic and protocol vectors from ok-dmrlib
 * (https://github.com/OK-DMR/ok-dmrlib, okdmr/tests): used as data only.
 */
static const char *const CRC32_VECTORS[][2] = {
    // Rate 1/2 data
    { "d6790062620003bf000700000000000000000000", "210b9a3d" },
    // Rate 1/2 unconfirmed, Hytera IP/UDP packet
    { "45000038fb410000401125490c23380b0d0008fd0fa10fa10024276a0d1a22047fff"
      "ffff694728710f0a522c2d82534e6c0048564770402b",
      "82616528" },
    // Short data defined
    { "0600fb4f3d3f82afc6d80b42ce88668afc7d8b1807e83c308d95bb8be5dd59e95b28"
      "37e795af87005ae2a743535ca421601d",
      "c76ae25c" },
};

static const char *const DATA_HEADERS[] = {
    "023a2337fc2337fe820081a3",
    "01402337fc2337fe000ff83a",
    "434e2337fe2337fc84781bd1",
};

// TMS text message "ahoj", sequence number 85, ack requested, address 0x01
static const char TMS_AHOJ[] = "000de00101954461006800"
                               "6f006a00";
// TMS ack of message 53
static const char TMS_ACK_53[] = "00049f009520";

static constexpr size_t IP_UDP_BYTES = 28;
static constexpr uint32_t SRC_ID = 2308094;
static constexpr uint32_t DST_ID = 2308092;

static constexpr size_t MAX_BURSTS = DMR_DATA_TX_BYTES / DMR_DATA_BLOCK_BYTES;
// The largest unconfirmed packet: 42 rate 1/2 blocks after the header
static constexpr int LARGEST_BURSTS = 43;

using blockArray = uint8_t[MAX_BURSTS][DMR_DATA_BLOCK_BYTES];

static std::vector<uint8_t> fromHex(const std::string &hex)
{
    std::vector<uint8_t> out;

    for (size_t i = 0; (i + 1) < hex.size(); i += 2)
        out.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));

    return out;
}

static uint16_t headerCrc(const uint8_t *header)
{
    return ~crc_ccitt(header, 10) ^ 0xCCCC;
}

/**
 * Feed bursts to a reassembler.
 *
 * @return true if the last one completed a packet.
 */
static bool feedPacket(const blockArray &blocks, const int count,
                       struct dmrDataPacket *pkt)
{
    struct dmrDataRx rx;
    bool done = false;

    dmrData_rxReset(&rx);
    for (int i = 0; i < count; i++) {
        struct dmrDataBlock block;
        memcpy(block.data, blocks[i], DMR_DATA_BLOCK_BYTES);
        block.type = (i == 0) ? DMR_DATA_HEADER : DMR_DATA_RATE12;
        block.crcOk = false;
        done = dmrData_rxBlock(&rx, &block, pkt);
    }

    return done;
}

/**
 * Feed bursts to a reassembler, then read the message of the packet.
 *
 * @return true if they made a text message or ack.
 */
static bool feed(const blockArray &blocks, const int count,
                 struct dmrSmsMessage *msg)
{
    struct dmrDataPacket pkt;
    return feedPacket(blocks, count, &pkt) && dmrSms_decode(&pkt, msg);
}

/**
 * Build the bursts of a packet.
 *
 * @return number of bursts, data header included, or a negative errno value.
 */
static int encodePacket(const struct dmrDataPacket *pkt, blockArray &blocks)
{
    int ret = dmrData_encode(pkt, blocks[0]);
    return (ret < 0) ? ret : (1 + ret);
}

/**
 * Build the bursts of a message.
 *
 * @return number of blocks, or a negative errno value.
 */
static int encodeSms(const struct dmrSmsMessage *msg, blockArray &blocks)
{
    struct dmrDataPacket pkt;
    int ret = dmrSms_encode(msg, &pkt);
    return (ret < 0) ? ret : encodePacket(&pkt, blocks);
}

/**
 * Wrap a TMS PDU from another implementation in IPv4, UDP and an unconfirmed
 * data packet, as a radio would send it.
 *
 * @return number of blocks, data header included.
 */
static int wrapTms(const std::vector<uint8_t> &tms, blockArray &blocks)
{
    std::vector<uint8_t> pkt(IP_UDP_BYTES, 0x00);
    pkt[0] = 0x45;
    pkt[2] = 0;
    pkt[3] = IP_UDP_BYTES + tms.size();
    pkt[9] = 17;
    pkt[12] = 12;
    pkt[13] = (SRC_ID >> 16) & 0xFF;
    pkt[14] = (SRC_ID >> 8) & 0xFF;
    pkt[15] = SRC_ID & 0xFF;
    pkt[16] = 12;
    pkt[17] = (DST_ID >> 16) & 0xFF;
    pkt[18] = (DST_ID >> 8) & 0xFF;
    pkt[19] = DST_ID & 0xFF;
    pkt[20] = 0x0F;
    pkt[21] = 0xA7;
    pkt[22] = 0x0F;
    pkt[23] = 0xA7;
    pkt[25] = 8 + tms.size();
    pkt.insert(pkt.end(), tms.begin(), tms.end());

    size_t dataBlocks = (pkt.size() + 4 + 11) / 12;
    size_t userLen = (dataBlocks * 12) - 4;
    size_t pad = userLen - pkt.size();
    pkt.resize(userLen, 0x00);

    uint32_t crc = crc_dmr32(pkt.data(), pkt.size());
    for (int i = 0; i < 4; i++)
        pkt.push_back((crc >> (8 * i)) & 0xFF);

    uint8_t *h = blocks[0];
    memset(h, 0x00, 12);
    h[0] = 0x02;
    h[1] = 0x40 | pad;
    h[2] = (DST_ID >> 16) & 0xFF;
    h[3] = (DST_ID >> 8) & 0xFF;
    h[4] = DST_ID & 0xFF;
    h[5] = (SRC_ID >> 16) & 0xFF;
    h[6] = (SRC_ID >> 8) & 0xFF;
    h[7] = SRC_ID & 0xFF;
    h[8] = 0x80 | dataBlocks;
    uint16_t hcrc = headerCrc(h);
    h[10] = hcrc >> 8;
    h[11] = hcrc & 0xFF;

    memcpy(blocks[1], pkt.data(), pkt.size());
    return 1 + dataBlocks;
}

TEST_CASE("DMR packet data CRC-32 matches captured traffic", "[dmr][crc]")
{
    for (const auto &vector : CRC32_VECTORS) {
        std::vector<uint8_t> data = fromHex(vector[0]);
        std::vector<uint8_t> crc = fromHex(vector[1]);
        uint32_t expected = crc[0] | (crc[1] << 8) | (crc[2] << 16)
                          | ((uint32_t)crc[3] << 24);

        REQUIRE(crc_dmr32(data.data(), data.size()) == expected);
    }
}

TEST_CASE("DMR data header CRC matches captured traffic", "[dmr][crc]")
{
    for (const char *hex : DATA_HEADERS) {
        std::vector<uint8_t> h = fromHex(hex);
        REQUIRE(headerCrc(h.data()) == ((h[10] << 8) | h[11]));
    }
}

TEST_CASE("DMR SMS decodes a TMS message of another implementation",
          "[dmr][sms]")
{
    blockArray blocks;
    struct dmrSmsMessage msg;
    int count = wrapTms(fromHex(TMS_AHOJ), blocks);

    REQUIRE(feed(blocks, count, &msg));
    REQUIRE(std::string(msg.text) == "ahoj");
    REQUIRE(msg.seq == 85);
    REQUIRE(msg.ackRequested);
    REQUIRE(msg.ack == false);
    REQUIRE(msg.src == SRC_ID);
    REQUIRE(msg.dst == DST_ID);
}

TEST_CASE("DMR SMS builds TMS acks as other implementations", "[dmr][sms]")
{
    blockArray blocks;
    struct dmrSmsMessage msg = {};
    msg.src = SRC_ID;
    msg.dst = DST_ID;
    msg.seq = 53;
    msg.ack = true;

    int count = encodeSms(&msg, blocks);
    REQUIRE(count == 5); // 34 bytes of IP, UDP and TMS, plus the CRC-32

    std::vector<uint8_t> ack = fromHex(TMS_ACK_53);
    REQUIRE(memcmp(blocks[1] + IP_UDP_BYTES, ack.data(), ack.size()) == 0);

    struct dmrSmsMessage rx;
    REQUIRE(feed(blocks, count, &rx));
    REQUIRE(rx.ack);
    REQUIRE(rx.seq == 53);
}

TEST_CASE("DMR SMS round trip", "[dmr][sms]")
{
    blockArray blocks;
    struct dmrSmsMessage msg = {};
    msg.src = SRC_ID;
    msg.dst = DST_ID;
    msg.seq = 100;
    strcpy(msg.text, "Hello from OpenRTX");

    int count = encodeSms(&msg, blocks);
    REQUIRE(count > 1);
    REQUIRE(count <= LARGEST_BURSTS);

    SECTION("Headers are valid")
    {
        REQUIRE(headerCrc(blocks[0]) == ((blocks[0][10] << 8) | blocks[0][11]));
        REQUIRE((blocks[0][8] & 0x7F) == (count - 1));

        // IPv4 header checksum: the sum over the header folds to zero
        uint32_t sum = 0;
        for (int i = 0; i < 20; i += 2)
            sum += (blocks[1][i] << 8) | blocks[1][i + 1];
        while (sum >> 16)
            sum = (sum & 0xFFFF) + (sum >> 16);
        REQUIRE(sum == 0xFFFF);
    }

    SECTION("Decodes to the same message")
    {
        struct dmrSmsMessage rx;
        REQUIRE(feed(blocks, count, &rx));
        REQUIRE(std::string(rx.text) == msg.text);
        REQUIRE(rx.src == SRC_ID);
        REQUIRE(rx.dst == DST_ID);
        REQUIRE(rx.seq == 100);
        REQUIRE(rx.ackRequested == false);
    }

    SECTION("A bit error is rejected")
    {
        struct dmrSmsMessage rx;
        blocks[2][3] ^= 0x10;
        REQUIRE(feed(blocks, count, &rx) == false);
    }
}

TEST_CASE("DMR SMS text length limits", "[dmr][sms]")
{
    blockArray blocks;
    struct dmrSmsMessage msg = {};
    msg.src = SRC_ID;
    msg.dst = DST_ID;

    memset(msg.text, 'x', DMR_SMS_TEXT_MAX);
    msg.text[DMR_SMS_TEXT_MAX] = '\0';
    int count = encodeSms(&msg, blocks);
    REQUIRE(count == 15); // Header, 162 bytes of packet and the CRC-32

    struct dmrSmsMessage rx;
    REQUIRE(feed(blocks, count, &rx));
    REQUIRE(strlen(rx.text) == DMR_SMS_TEXT_MAX);

    msg.text[0] = '\0';
    REQUIRE(encodeSms(&msg, blocks) == -EINVAL);
}

TEST_CASE("DMR data packets of any SAP", "[dmr][data]")
{
    static blockArray blocks;
    static struct dmrDataPacket pkt;
    static struct dmrDataPacket rx;

    pkt.src = SRC_ID;
    pkt.dst = 91;
    pkt.sap = DMR_SAP_PROPRIETARY;
    pkt.group = true;
    pkt.rate = DMR_DATA_RATE12;

    SECTION("Round trip, header fields kept")
    {
        pkt.len = 37;
        for (size_t i = 0; i < pkt.len; i++)
            pkt.data[i] = i * 7;

        int count = encodePacket(&pkt, blocks);
        REQUIRE(count == 5);
        REQUIRE(feedPacket(blocks, count, &rx));
        REQUIRE(rx.len == pkt.len);
        REQUIRE(memcmp(rx.data, pkt.data, pkt.len) == 0);
        REQUIRE(rx.sap == DMR_SAP_PROPRIETARY);
        REQUIRE(rx.group);
        REQUIRE(rx.src == SRC_ID);
        REQUIRE(rx.dst == 91);
    }

    SECTION("The MTU fits in the largest packet")
    {
        pkt.len = DMR_DATA_MTU;
        memset(pkt.data, 0xC0, pkt.len);
        int count = encodePacket(&pkt, blocks);
        REQUIRE(count == LARGEST_BURSTS);
        REQUIRE(feedPacket(blocks, count, &rx));
        REQUIRE(rx.len == DMR_DATA_MTU);
    }

    SECTION("Empty and oversized packets are refused")
    {
        pkt.len = 0;
        REQUIRE(encodePacket(&pkt, blocks) == -EINVAL);
        pkt.len = DMR_DATA_MTU + 1;
        REQUIRE(encodePacket(&pkt, blocks) == -EINVAL);
    }
}

TEST_CASE("DMR defined short data", "[dmr][data]")
{
    static blockArray blocks;
    static struct dmrDataPacket pkt;
    static struct dmrDataPacket rx;

    // Hytera text of an AnyTone in H-SMS mode, "HYT TEST", from dmrgo
    std::vector<uint8_t> hsms =
        fromHex("4500480059005400200054004500530054000000");

    pkt.src = SRC_ID;
    pkt.dst = DST_ID;
    pkt.sap = DMR_SAP_SHORT_DATA;
    pkt.format = DMR_DATA_DEFINED;
    pkt.dd = DMR_DD_BCD;
    pkt.rate = DMR_DATA_RATE12;
    pkt.len = hsms.size();
    memcpy(pkt.data, hsms.data(), hsms.size());

    // 20 octets and the CRC-32: two blocks, no padding
    int count = encodePacket(&pkt, blocks);
    REQUIRE(count == 3);

    // DD_HEAD, ETSI TS 102 361-1 Table 9.17C
    const uint8_t *h = blocks[0];
    REQUIRE((h[0] & 0x0F) == 0x0D);     // Data packet format
    REQUIRE((h[0] & 0x30) == 0x00);     // Appended blocks, high bits
    REQUIRE(h[1] == 0xA2);              // SAP, appended blocks
    REQUIRE((h[8] >> 2) == DMR_DD_BCD); // DD format
    REQUIRE((h[8] & 0x01) == 0x01);     // Full message
    REQUIRE(h[9] == 0);                 // Bit padding
    REQUIRE(((h[10] << 8) | h[11]) == headerCrc(h));

    REQUIRE(feedPacket(blocks, count, &rx));
    REQUIRE(rx.format == DMR_DATA_DEFINED);
    REQUIRE(rx.dd == DMR_DD_BCD);
    REQUIRE(rx.sap == DMR_SAP_SHORT_DATA);
    REQUIRE(rx.len == hsms.size());
    REQUIRE(memcmp(rx.data, hsms.data(), hsms.size()) == 0);

    // Padding is given in bits
    pkt.len = 5;
    count = encodePacket(&pkt, blocks);
    REQUIRE(count == 2);
    REQUIRE(blocks[0][9] == (12 - 4 - 5) * 8);
    REQUIRE(feedPacket(blocks, count, &rx));
    REQUIRE(rx.len == 5);
}

/**
 * A received unconfirmed packet holding the given IPv4 packet.
 */
static struct dmrDataPacket ipPacket(const std::vector<uint8_t> &ip)
{
    struct dmrDataPacket pkt = {};

    pkt.src = SRC_ID;
    pkt.dst = DST_ID;
    pkt.sap = DMR_SAP_IP;
    pkt.format = DMR_DATA_UNCONFIRMED;
    pkt.len = ip.size();
    memcpy(pkt.data, ip.data(), ip.size());
    return pkt;
}

/**
 * A received unconfirmed packet holding a UDP datagram to port, from a
 * payload in hex.
 */
static struct dmrDataPacket udpPacket(const uint16_t port, const char *hex)
{
    struct dmrDataPacket pkt = {};
    std::vector<uint8_t> payload = fromHex(hex);

    memcpy(pkt.data + DMR_UDP_HEADER_BYTES, payload.data(), payload.size());
    dmrUdp_wrap(&pkt, payload.size(), SRC_ID, DST_ID, port, 1);
    return pkt;
}

/**
 * A received defined short data packet, from its data in hex.
 */
static struct dmrDataPacket definedPacket(const uint8_t dd, const char *hex)
{
    struct dmrDataPacket pkt = {};
    std::vector<uint8_t> data = fromHex(hex);

    pkt.src = SRC_ID;
    pkt.dst = DST_ID;
    pkt.sap = DMR_SAP_SHORT_DATA;
    pkt.format = DMR_DATA_DEFINED;
    pkt.dd = dd;
    pkt.len = data.size();
    memcpy(pkt.data, data.data(), data.size());
    return pkt;
}

TEST_CASE("DMR SMS reads captured messages of other radios", "[dmr][sms]")
{
    struct dmrSmsMessage msg;

    /*
     * From the hbnet notes on SMS formats
     * (https://github.com/kf7eel/hbnet/wiki/SMS-GPS-Data-Formats), the IPv4
     * packets only: an MD-380 with md380tools, TMS, its text after CR LF...
     */
    struct dmrDataPacket pkt =
        ipPacket(fromHex("4500002e000400004011204a0c301eb70c00238b0fa70fa7"
                         "001a09e40010a00085040d000a0054004500530054000000"));
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_TMS);
    REQUIRE(std::string(msg.text) == "TEST");

    // ...and an AnyTone in DMR Standard mode
    pkt = ipPacket(fromHex("450000280005000001115f4f0c301eb70c00238b13981398"
                           "00143e0c000d000a54004500530054000000"));
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_DMR_STANDARD);
    REQUIRE(std::string(msg.text) == "TEST");

    // Hytera text of an AnyTone in H-SMS mode, from dmrgo
    pkt = definedPacket(DMR_DD_BCD, "4500480059005400200054004500530054000000");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_HYTERA);
    REQUIRE(std::string(msg.text) == "HYT TEST");
}

TEST_CASE("DMR SMS tells the formats of port 5016 apart", "[dmr][sms]")
{
    struct dmrSmsMessage msg;
    struct dmrDataPacket pkt;

    // Payloads of the dmrgo tests
    pkt = udpPacket(5016, "000d000a410042000000");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_DMR_STANDARD);
    REQUIRE(std::string(msg.text) == "AB");

    pkt = udpPacket(5016, "00410042");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_ETSI_IP);
    REQUIRE(std::string(msg.text) == "AB");

    pkt = udpPacket(5016, "0041004200000000");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(std::string(msg.text) == "AB");

    // No text at all
    pkt = udpPacket(5016, "000d000a");
    REQUIRE_FALSE(dmrSms_decode(&pkt, &msg));

    // Other ports are not text
    pkt = udpPacket(4001, "00410042");
    REQUIRE_FALSE(dmrSms_decode(&pkt, &msg));
}

TEST_CASE("DMR SMS reads defined short data texts", "[dmr][sms]")
{
    struct dmrSmsMessage msg;
    struct dmrDataPacket pkt;

    pkt = definedPacket(DMR_DD_ISO8859_1, "48454c4c4f");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(msg.format == DMR_SMS_DEFINED);
    REQUIRE(std::string(msg.text) == "HELLO");

    pkt = definedPacket(DMR_DD_UTF16LE, "480049000000");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(std::string(msg.text) == "HI");

    pkt = definedPacket(DMR_DD_UTF16BE, "00480049");
    REQUIRE(dmrSms_decode(&pkt, &msg));
    REQUIRE(std::string(msg.text) == "HI");

    // BCD digits without the Hytera layout, and binary data, are not text
    pkt = definedPacket(DMR_DD_BCD, "5551234f");
    REQUIRE_FALSE(dmrSms_decode(&pkt, &msg));
    pkt = definedPacket(DMR_DD_BINARY, "48454c4c4f");
    REQUIRE_FALSE(dmrSms_decode(&pkt, &msg));
}

TEST_CASE("DMR SMS round trip in every format", "[dmr][sms]")
{
    static blockArray blocks;

    for (uint8_t format = 0; format < DMR_SMS_FORMAT_COUNT; format++) {
        struct dmrSmsMessage msg = {};
        struct dmrSmsMessage rx;

        msg.src = SRC_ID;
        msg.dst = DST_ID;
        msg.format = format;
        msg.seq = 9;
        strcpy(msg.text, "Format test, 1 2 3");

        int count = encodeSms(&msg, blocks);
        REQUIRE(count > 1);
        REQUIRE(feed(blocks, count, &rx));
        REQUIRE(rx.format == format);
        REQUIRE(std::string(rx.text) == msg.text);
        REQUIRE(rx.src == SRC_ID);
        REQUIRE(rx.dst == DST_ID);
    }

    // As dmrgo builds them
    struct dmrSmsMessage msg = {};
    struct dmrDataPacket pkt;
    msg.src = SRC_ID;
    msg.dst = DST_ID;
    strcpy(msg.text, "AB");

    msg.format = DMR_SMS_DMR_STANDARD;
    REQUIRE(dmrSms_encode(&msg, &pkt) == 0);
    std::vector<uint8_t> payload(pkt.data + DMR_UDP_HEADER_BYTES,
                                 pkt.data + pkt.len);
    REQUIRE(payload == fromHex("000d000a410042000000"));

    msg.format = DMR_SMS_ETSI_IP;
    REQUIRE(dmrSms_encode(&msg, &pkt) == 0);
    payload.assign(pkt.data + DMR_UDP_HEADER_BYTES, pkt.data + pkt.len);
    REQUIRE(payload == fromHex("00410042"));

    msg.format = DMR_SMS_HYTERA;
    REQUIRE(dmrSms_encode(&msg, &pkt) == 0);
    REQUIRE(pkt.format == DMR_DATA_DEFINED);
    REQUIRE(pkt.dd == DMR_DD_BCD);
    REQUIRE(pkt.sap == DMR_SAP_SHORT_DATA);
    payload.assign(pkt.data, pkt.data + pkt.len);
    REQUIRE(payload == fromHex("0000410042000000"));

    // Only TMS has acks
    msg.ack = true;
    REQUIRE(dmrSms_encode(&msg, &pkt) == -EINVAL);
}

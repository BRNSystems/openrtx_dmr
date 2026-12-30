/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <random>
#include <vector>

#include "protocols/data/dmr_udp.h"

static constexpr uint32_t SRC = 2308092; // 0x2337FC
static constexpr uint32_t DST = 2308093;

/// A datagram with two different ports.
static struct dmrDataPacket datagram(const uint16_t srcPort,
                                     const uint16_t dstPort, const size_t len)
{
    struct dmrDataPacket pkt = {};
    for (size_t i = 0; i < len; i++)
        pkt.data[DMR_UDP_HEADER_BYTES + i] = i + 1;

    // The source port is changed after: the sum stays right by swapping
    // the difference into the checksum
    dmrUdp_wrap(&pkt, len, SRC, DST, dstPort, 0xBEEF);
    uint32_t sum = (pkt.data[26] << 8) | pkt.data[27];
    sum = (~sum & 0xFFFF) + (~dstPort & 0xFFFF) + srcPort;
    sum = (sum & 0xFFFF) + (sum >> 16);
    sum = (sum & 0xFFFF) + (sum >> 16);
    sum = ~sum & 0xFFFF;
    if (sum == 0)
        sum = 0xFFFF;
    pkt.data[20] = srcPort >> 8;
    pkt.data[21] = srcPort;
    pkt.data[26] = sum >> 8;
    pkt.data[27] = sum;
    return pkt;
}

static bool same(const struct dmrDataPacket &a, const struct dmrDataPacket &b)
{
    return (a.len == b.len) && (a.sap == b.sap) && (a.src == b.src)
        && (a.dst == b.dst) && (memcmp(a.data, b.data, a.len) == 0);
}

TEST_CASE("DMR UDP header compressed as in TS 102 361-3 table 7.14",
          "[dmr][udp]")
{
    struct Case {
        uint16_t srcPort, dstPort;
        std::vector<uint8_t> header;
    };
    const Case cases[] = {
        { 5016, 5016, { 0xBE, 0xEF, 0x00, 1, 1 } },
        { 4007, 5017, { 0xBE, 0xEF, 0x00, 98, 2 } },
        { 1000, 5016, { 0xBE, 0xEF, 0x00, 0, 1, 0x03, 0xE8 } },
        { 5017, 1000, { 0xBE, 0xEF, 0x00, 2, 0, 0x03, 0xE8 } },
        { 1000, 2000, { 0xBE, 0xEF, 0x00, 0, 0, 0x03, 0xE8, 0x07, 0xD0 } },
    };

    for (const Case &c : cases) {
        struct dmrDataPacket pkt = datagram(c.srcPort, c.dstPort, 3);
        REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_ALL));
        REQUIRE(pkt.sap == DMR_SAP_UDP_IP_HC);

        std::vector<uint8_t> expected = c.header;
        expected.insert(expected.end(), { 1, 2, 3 });
        REQUIRE(std::vector<uint8_t>(pkt.data, pkt.data + pkt.len) == expected);
    }
}

TEST_CASE("DMR UDP headers come back as they were", "[dmr][udp]")
{
    for (size_t len = 0; len <= DMR_UDP_PAYLOAD_MAX; len++) {
        const uint16_t srcPort = (len % 3) ? (len * 131) : 5016;
        const uint16_t dstPort = (len % 5) ? (len * 7 + 1) : 5017;
        const struct dmrDataPacket before = datagram(srcPort, dstPort, len);

        struct dmrDataPacket pkt = before;
        REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_ALL));
        REQUIRE(pkt.len <= (before.len - 19));
        REQUIRE(dmrUdp_expand(&pkt));
        REQUIRE(same(pkt, before));

        uint16_t port;
        const uint8_t *payload;
        size_t payloadLen;
        REQUIRE(dmrUdp_unwrap(&pkt, &port, &payload, &payloadLen));
        REQUIRE(port == dstPort);
        REQUIRE(payloadLen == len);
    }
}

TEST_CASE("DMR UDP compression modes", "[dmr][udp]")
{
    struct dmrDataPacket pkt = datagram(1000, 2000, 10);
    REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_OFF) == false);
    REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_AUTO));
    REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_AUTO) == false);

    for (uint16_t port : { 4000, 4007, 4099 }) {
        pkt = datagram(1000, port, 10);
        REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_AUTO) == false);
        pkt = datagram(port, 1000, 10);
        REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_AUTO) == false);
        REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_ALL));
    }
}

TEST_CASE("DMR UDP headers that cannot be rebuilt stay", "[dmr][udp]")
{
    struct dmrDataPacket pkt = datagram(1000, 2000, 40);

    SECTION("options")
    {
        pkt.data[0] = 0x46;
    }
    SECTION("another protocol")
    {
        pkt.data[9] = 1;
    }
    SECTION("first fragment")
    {
        pkt.data[6] = 0x20;
    }
    SECTION("later fragment")
    {
        pkt.data[7] = 1;
    }
    SECTION("another source")
    {
        pkt.src++;
    }
    SECTION("another network")
    {
        pkt.data[16] = 13;
    }
    SECTION("talkgroup")
    {
        pkt.group = true;
    }
    SECTION("shorter UDP length")
    {
        pkt.data[25]--;
    }
    SECTION("shorter packet")
    {
        pkt.len--;
    }

    const struct dmrDataPacket before = pkt;
    REQUIRE(dmrUdp_compress(&pkt, DMR_UDP_COMPRESS_ALL) == false);
    REQUIRE(same(pkt, before));
}

TEST_CASE("DMR UDP compressed headers of others", "[dmr][udp]")
{
    struct dmrDataPacket pkt = {};
    pkt.src = SRC;
    pkt.dst = 91;
    pkt.sap = DMR_SAP_UDP_IP_HC;
    pkt.format = DMR_DATA_UNCONFIRMED;
    pkt.len = 6;
    const uint8_t header[] = { 0, 1, 0x12, 1, 1, 0x55 };
    memcpy(pkt.data, header, sizeof(header));

    SECTION("from a computer to a talkgroup")
    {
        REQUIRE(dmrUdp_expand(&pkt));
        const uint8_t addresses[] = { 13, 0x23, 0x37, 0xFC, 225, 0, 0, 91 };
        REQUIRE(memcmp(pkt.data + 12, addresses, 8) == 0);
        REQUIRE(pkt.len == 29);
        REQUIRE(pkt.data[28] == 0x55);
        return;
    }

    SECTION("reserved opcodes")
    {
        pkt.data[3] |= 0x80;
    }
    SECTION("reserved network")
    {
        pkt.data[2] = 0x30;
    }
    SECTION("unknown port identifier")
    {
        pkt.data[4] = 3;
    }
    SECTION("port missing")
    {
        pkt.data[4] = 0;
    }
    SECTION("too short")
    {
        pkt.len = 4;
    }
    SECTION("too long with full headers")
    {
        pkt.len = 5 + DMR_UDP_PAYLOAD_MAX + 1;
    }
    SECTION("another service")
    {
        pkt.sap = DMR_SAP_IP;
    }

    const struct dmrDataPacket before = pkt;
    REQUIRE(dmrUdp_expand(&pkt) == false);
    REQUIRE(same(pkt, before));
}

TEST_CASE("DMR UDP headers from noise stay inside the packet", "[dmr][udp]")
{
    std::mt19937 rng(1);

    for (int i = 0; i < 20000; i++) {
        struct dmrDataPacket pkt = {};
        for (uint8_t &byte : pkt.data)
            byte = rng();
        pkt.data[2] &= 0x33;
        pkt.data[3] &= 0x03;
        pkt.data[4] &= 0x03;
        pkt.sap = DMR_SAP_UDP_IP_HC;
        pkt.format = DMR_DATA_UNCONFIRMED;
        pkt.len = rng() % (DMR_DATA_MTU + 1);
        if (dmrUdp_expand(&pkt))
            REQUIRE(pkt.len <= DMR_DATA_MTU);
    }
}

TEST_CASE("An IPv4 packet without a DMR header gives its IDs", "[dmr][udp]")
{
    struct dmrDataPacket pkt = {};
    struct dmrDataPacket got = {};
    static const char TEXT[] = "over M17";

    memcpy(pkt.data + DMR_UDP_HEADER_BYTES, TEXT, sizeof(TEXT));

    SECTION("To a radio")
    {
        dmrUdp_wrap(&pkt, sizeof(TEXT), 2308093, 2308094, 5000, 7);
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len));
        REQUIRE(got.group == false);
        REQUIRE(got.dst == 2308094);
    }

    SECTION("To a talkgroup")
    {
        dmrUdp_wrapGroup(&pkt, sizeof(TEXT), 2308093, 91, 5000, 7);
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len));
        REQUIRE(got.group);
        REQUIRE(got.dst == 91);
    }

    REQUIRE(got.src == 2308093);
    REQUIRE(got.sap == DMR_SAP_IP);
    REQUIRE(got.len == pkt.len);
    REQUIRE(memcmp(got.data, pkt.data, pkt.len) == 0);
}

TEST_CASE("IPv4 packets that are damaged or foreign are refused", "[dmr][udp]")
{
    struct dmrDataPacket pkt = {};
    struct dmrDataPacket got = {};

    dmrUdp_wrap(&pkt, 10, 2308093, 2308094, 5000, 7);
    REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len));

    SECTION("Cut short")
    {
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len - 1) == false);
        REQUIRE(dmrUdp_readIp(&got, pkt.data, 19) == false);
        REQUIRE(dmrUdp_readIp(&got, pkt.data, 0) == false);
    }

    SECTION("Longer than a DMR packet")
    {
        REQUIRE(dmrUdp_readIp(&got, pkt.data, DMR_DATA_MTU + 1) == false);
    }

    SECTION("Header checksum")
    {
        pkt.data[8]--;
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len) == false);
    }

    SECTION("Header length outside the packet")
    {
        pkt.data[0] = 0x4F;
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len) == false);
        pkt.data[0] = 0x44;
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len) == false);
    }

    SECTION("Another network, its checksum right")
    {
        pkt.data[12] = 13; // 12 before: the sum goes down by 0x100
        pkt.data[10]--;
        REQUIRE(dmrUdp_readIp(&got, pkt.data, pkt.len) == false);
    }
}

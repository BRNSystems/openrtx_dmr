/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "protocols/data/dmr_data.h"
#include "protocols/data/dmr_lrrp.h"
#include "protocols/data/dmr_udp.h"

/*
 * Location reports from ok-dmrlib (https://github.com/OK-DMR/ok-dmrlib,
 * okdmr/tests/dmrlib/motorola/test_lrrp.py): the example of the LRRP
 * documentation, then reports captured from radios.
 */
static constexpr const char *EXAMPLE_REPORT =
    "071A22042468ACE0341F4DBC778051118ECD8D118AD47B00636C0006";
static constexpr const char *CIRCLE_REPORT =
    "0d162204c00000005148610c340ad0ecf70c126c003656a2";
static constexpr const char *POINT_3D_REPORT =
    "0d1a22047fffffff69486109950ad0ecd28338156c000856a270400a";
static constexpr const char *POINT_2D_REPORT =
    "0D0F22042468ACE066118ECD8D118AD47B";
static constexpr const char *ERROR_REPORT = "070C22042468ACE0390503515355";
static constexpr const char *STOP_REQUEST = "0F0622042468ACE0";

static constexpr const char *CAPTURED[] = {
    "0d162204c00000005148610be00ad0ecaa0b5b6c000956a2",
    "0d162204c00000005148610e0c0ad0ec0d0a736c001056a2",
    "0d1a22047fffffff6948610e0c0ad0ec0d8337606c001056a2704001",
    "0d162204c00000005148610b2b0ad0eca109796c000256a2",
    "0d1a22047fffffff6948610b4a0ad0ec9d833c516c000656a2704007",
    "0d162204c00000005148610b430ad0ec78083e6c000456a2",
    "0d162204c000000051486109b90ad0eb120a4e6c002556a2",
    "0d1a22047fffffff69486109b90ad0eb12833f656c002556a2704009",
    "0d162204c0000000514861096a0ad0ebdb091c6c000756a2",
    "0d1a22047fffffff69486108d70ad0ec15833f546c000456a2704005",
};

static std::vector<uint8_t> fromHex(const char *hex)
{
    std::vector<uint8_t> out;

    for (size_t i = 0; hex[i] != '\0'; i += 2) {
        char byte[3] = { hex[i], hex[i + 1], '\0' };
        out.push_back(strtoul(byte, nullptr, 16));
    }

    return out;
}

static bool decode(const char *hex, struct dmrPosition *pos)
{
    std::vector<uint8_t> doc = fromHex(hex);
    return dmrLrrp_decodeReport(doc.data(), doc.size(), pos);
}

static struct dmrPosition position(int32_t lat, int32_t lon)
{
    struct dmrPosition pos = {};

    pos.latitude = lat;
    pos.longitude = lon;
    pos.speed = DMR_LRRP_UNKNOWN;
    pos.course = DMR_LRRP_UNKNOWN;
    return pos;
}

TEST_CASE("LRRP reads the documentation example", "[dmr][lrrp]")
{
    struct dmrPosition pos;

    REQUIRE(decode(EXAMPLE_REPORT, &pos));
    REQUIRE(pos.latitude == 12345345);
    REQUIRE(pos.longitude == 24668866);
    REQUIRE(pos.year == 2003);
    REQUIRE(pos.month == 6);
    REQUIRE(pos.day == 30);
    REQUIRE(pos.hour == 7);
    REQUIRE(pos.minute == 30);
    REQUIRE(pos.second == 0);
    REQUIRE(pos.speed == 0); // 6/128 m/s
    REQUIRE(pos.course == DMR_LRRP_UNKNOWN);

    REQUIRE(decode(POINT_2D_REPORT, &pos));
    REQUIRE(pos.latitude == 12345345);
    REQUIRE(pos.longitude == 24668866);
    REQUIRE(pos.year == 0);
}

TEST_CASE("LRRP reads captured reports", "[dmr][lrrp]")
{
    struct dmrPosition pos;

    REQUIRE(decode(CIRCLE_REPORT, &pos));
    REQUIRE(pos.latitude == 50891549);
    REQUIRE(pos.longitude == 15210163);
    REQUIRE(pos.speed == 2); // 54/128 m/s
    REQUIRE(pos.course == 324);

    REQUIRE(decode(POINT_3D_REPORT, &pos));
    REQUIRE(pos.latitude == 50891521);
    REQUIRE(pos.longitude == 15210160);
    REQUIRE(pos.course == 324);

    for (const char *sample : CAPTURED) {
        REQUIRE(decode(sample, &pos));
        REQUIRE(std::abs(pos.latitude - 50891500) < 2000);
        REQUIRE(std::abs(pos.longitude - 15210000) < 2000);
    }
}

TEST_CASE("LRRP rejects documents without a position", "[dmr][lrrp]")
{
    struct dmrPosition pos;

    REQUIRE_FALSE(decode(ERROR_REPORT, &pos));
    REQUIRE_FALSE(decode(STOP_REQUEST, &pos));

    // Cut inside the position
    std::vector<uint8_t> doc = fromHex(CIRCLE_REPORT);
    REQUIRE_FALSE(dmrLrrp_decodeReport(doc.data(), 12, &pos));
}

TEST_CASE("LRRP reports round trip", "[dmr][lrrp]")
{
    static constexpr int32_t POINTS[][2] = {
        { 50891549, 15210163 },
        { -33868820, 151209290 },
        { 40712776, -74005974 },
        { -54801912, -68302951 },
        { 0, 0 },
        { 89999999, 179999999 },
        { -89999999, -179999999 },
    };
    uint8_t doc[DMR_LRRP_DOC_MAX];

    for (const auto &point : POINTS) {
        struct dmrPosition in = position(point[0], point[1]);
        in.speed = 87;
        in.course = 271;
        in.year = 2026;
        in.month = 11;
        in.day = 17;
        in.hour = 23;
        in.minute = 59;
        in.second = 58;

        size_t len = dmrLrrp_encodeReport(&in, doc);
        REQUIRE(len <= DMR_LRRP_DOC_MAX);

        struct dmrPosition out;
        REQUIRE(dmrLrrp_decodeReport(doc, len, &out));
        REQUIRE(std::abs(out.latitude - in.latitude) <= 1);
        REQUIRE(std::abs(out.longitude - in.longitude) <= 1);
        REQUIRE(out.speed == 87);
        REQUIRE(out.course == 270); // Sent in steps of 2 degrees
        REQUIRE(out.year == 2026);
        REQUIRE(out.month == 11);
        REQUIRE(out.day == 17);
        REQUIRE(out.hour == 23);
        REQUIRE(out.minute == 59);
        REQUIRE(out.second == 58);
    }
}

TEST_CASE("LRRP reports have the layout BrandMeister takes", "[dmr][lrrp]")
{
    struct dmrPosition pos = position(50891549, 15210163);
    uint8_t doc[DMR_LRRP_DOC_MAX];

    pos.speed = DMR_LRRP_UNKNOWN;
    pos.course = DMR_LRRP_UNKNOWN;
    size_t len = dmrLrrp_encodeReport(&pos, doc);

    /*
     * Triggered report, 17 bytes of tokens: request ID, circle with a 10 m
     * radius. The coordinates are those of the position exactly, not the
     * ones of CIRCLE_REPORT, which only round to it.
     */
    std::vector<uint8_t> expected = fromHex("0d11220400000001514861"
                                            "0c2b0ad0ecf90a00");
    REQUIRE(len == expected.size());
    REQUIRE(memcmp(doc, expected.data(), len) == 0);
}

TEST_CASE("LRRP positions as text", "[dmr][lrrp]")
{
    struct dmrPosition pos = position(50891549, -15210163);
    char text[48];

    dmrLrrp_format(&pos, text, sizeof(text));
    REQUIRE(strcmp(text, "50.89154N 15.21016W") == 0);

    pos.latitude = -33868820;
    pos.longitude = 151209290;
    pos.speed = 4;
    pos.course = 324;
    dmrLrrp_format(&pos, text, sizeof(text));
    REQUIRE(strcmp(text, "33.86882S 151.20929E 4km/h 324deg") == 0);

    // Leading zeroes of the decimals, and a buffer too short
    pos = position(1000005, -50);
    dmrLrrp_format(&pos, text, sizeof(text));
    REQUIRE(strcmp(text, "1.00000N 0.00005W") == 0);

    dmrLrrp_format(&pos, text, 6);
    REQUIRE(strcmp(text, "1.000") == 0);
}

TEST_CASE("BrandMeister APRS gateway of a DMR ID", "[dmr][lrrp]")
{
    REQUIRE(dmrLrrp_aprsGateway(2311234) == 231999);
    REQUIRE(dmrLrrp_aprsGateway(3101234) == 310999);
    REQUIRE(dmrLrrp_aprsGateway(231123) == 0);
    REQUIRE(dmrLrrp_aprsGateway(231123401) == 0);
}

TEST_CASE("LRRP reports travel as UDP datagrams", "[dmr][lrrp]")
{
    struct dmrPosition pos = position(50891549, 15210163);
    struct dmrDataPacket pkt = {};

    size_t docLen = dmrLrrp_encodeReport(&pos, pkt.data + DMR_UDP_HEADER_BYTES);
    dmrUdp_wrap(&pkt, docLen, 2311234, 231999, DMR_LRRP_PORT, 7);
    REQUIRE(pkt.len == DMR_UDP_HEADER_BYTES + docLen);
    REQUIRE(pkt.src == 2311234);
    REQUIRE(pkt.dst == 231999);

    uint16_t port;
    const uint8_t *payload;
    size_t len;
    REQUIRE(dmrUdp_unwrap(&pkt, &port, &payload, &len));
    REQUIRE(port == DMR_LRRP_PORT);
    REQUIRE(len == docLen);

    struct dmrPosition out;
    REQUIRE(dmrLrrp_decodeReport(payload, len, &out));
    REQUIRE(out.latitude == pos.latitude);
}

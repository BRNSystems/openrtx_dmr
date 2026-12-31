/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/inet.h"
#include "core/net_address.h"
#include "core/netcard.h"
#include "core/settings.h"

static constexpr uint32_t OWN_ID = 2308092; // 0x2337FC
static constexpr uint32_t PEER_ID = 2308093;
static constexpr uint32_t FAR_ID = 3112345; // Another country
static constexpr uint8_t TCP = 6;
static constexpr uint8_t UDP = 17;
static constexpr uint8_t ICMP = 1;

static uint32_t ip(const char *text)
{
    uint32_t value = 0;
    const char *end = netAddress_read(text, &value);

    REQUIRE(end != nullptr);
    REQUIRE(*end == '\0');
    return value;
}

static void put16(uint8_t *p, const uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value & 0xFF;
}

static void put32(uint8_t *p, const uint32_t value)
{
    put16(p, value >> 16);
    put16(p + 2, value & 0xFFFF);
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/// Sum over the addresses and the rest of TCP or UDP: 0 when right.
static uint16_t transport(const std::vector<uint8_t> &p)
{
    const size_t len = p.size() - 20;
    const uint8_t rest[] = { 0, p[9], (uint8_t)(len >> 8), (uint8_t)len };
    uint32_t sum = inet_sum(0, p.data() + 12, 8);
    sum = inet_sum(sum, rest, sizeof(rest));
    return inet_fold(inet_sum(sum, p.data() + 20, len));
}

static std::vector<uint8_t> packet(const uint8_t protocol, const uint32_t src,
                                   const uint32_t dst,
                                   const std::vector<uint8_t> &payload)
{
    std::vector<uint8_t> p(20);

    p[0] = 0x45;
    put16(&p[2], 20 + payload.size());
    p[8] = 64;
    p[9] = protocol;
    put32(&p[12], src);
    put32(&p[16], dst);
    put16(&p[10], inet_checksum(p.data(), 20));
    p.insert(p.end(), payload.begin(), payload.end());

    if (protocol == ICMP)
        put16(&p[22], inet_checksum(&p[20], payload.size()));
    else
        put16(&p[20 + ((protocol == TCP) ? 16 : 6)], transport(p));
    return p;
}

static std::vector<uint8_t> bytes(const size_t n, const uint8_t first)
{
    std::vector<uint8_t> v(n);

    for (size_t i = 0; i < n; i++)
        v[i] = (uint8_t)(first + (i * 7));
    v[2] = v[3] = v[6] = v[7] = 0;
    if (n > 17)
        v[16] = v[17] = 0;
    return v;
}

TEST_CASE("Reading an own address", "[net_address]")
{
    uint32_t a = 0;
    uint32_t mask = 0;

    REQUIRE(netAddress_parse("44.128.100.200", &a, &mask));
    REQUIRE(a == 0x2C8064C8);
    REQUIRE(mask == 0xFFFFFF00);
    REQUIRE(netAddress_parse("10.184.1.2/16", &a, &mask));
    REQUIRE(mask == 0xFFFF0000);

    for (const char *bad :
         { "", "44", "44.1.2", "44.1.2.", "44.1.2.256", "44.1.2.3.4",
           "44.1.2.3/", "44.1.2.3/7", "44.1.2.3/30", "44.1.2.3/24x", " 44.1.2.3",
           "44.1.2.0", "44.1.2.255", "0.1.2.3", "127.0.0.1", "224.0.0.1",
           "255.255.255.255", "a.b.c.d", "44.1.2.99999999999" }) {
        INFO(bad);
        REQUIRE_FALSE(netAddress_parse(bad, &a, &mask));
    }
}

TEST_CASE("An invalid own address falls back to a private one",
          "[net_address]")
{
    for (const char *own : { "", "nonsense" }) {
        netAddress_set(NET_ADDRESS_OWN, own, OWN_ID);
        REQUIRE(netAddress_pc() == ip("10.184.55.252"));
        REQUIRE(netAddress_radio() == ip("10.184.255.1"));
        REQUIRE(netAddress_mask() == 0xFFFF0000);
    }
}

TEST_CASE("Address 12.ID", "[net_address]")
{
    netAddress_set(NET_ADDRESS_ID, "", OWN_ID);
    REQUIRE(netAddress_pc() == ip("12.35.55.252"));
    REQUIRE(netAddress_radio() == ip("12.255.255.1"));
    REQUIRE(netAddress_mask() == 0xFF000000);
    REQUIRE(netAddress_ofId(FAR_ID) == NETCARD_IP(FAR_ID));
    REQUIRE(netAddress_toId(NETCARD_IP(FAR_ID)) == FAR_ID);
    REQUIRE(netAddress_toId(ip("10.184.55.253")) == 0);
    REQUIRE(netAddress_toId(ip("12.255.255.1")) == 0);
    netAddress_set(NET_ADDRESS_ID, "", 0);
    REQUIRE(netAddress_pc() == ip("12.255.255.2"));
}

TEST_CASE("Private addresses", "[net_address]")
{
    netAddress_set(NET_ADDRESS_PRIVATE, "", OWN_ID);
    REQUIRE(netAddress_pc() == ip("10.184.55.252"));
    REQUIRE(netAddress_radio() == ip("10.184.255.1"));
    REQUIRE(netAddress_mask() == 0xFFFF0000);

    // The rest of 10.x is another network
    REQUIRE(netAddress_toId(ip("10.0.0.1")) == 0);
    REQUIRE(netAddress_toId(ip("10.183.55.253")) == 0);
    REQUIRE(netAddress_toId(ip("10.185.55.253")) == 0);
    REQUIRE(netAddress_toId(ip("10.184.0.0")) == 0);
    REQUIRE(netAddress_toId(ip("10.184.255.255")) == 0);

    // Same start of the ID: nothing to know. Another one: once heard
    REQUIRE(netAddress_toId(ip("10.184.55.253")) == PEER_ID);
    const uint32_t far = netAddress_ofId(FAR_ID);
    REQUIRE((far >> 16) == 0x0AB8);
    REQUIRE(netAddress_toId(far) == FAR_ID);

    // An ID with the same end as the own one keeps its 12.x address
    const uint32_t twin = OWN_ID ^ 0x10000;
    REQUIRE(netAddress_ofId(twin) == NETCARD_IP(twin));

    // Unless the list has another for it
    const std::string list = "10.184.7.7 " + std::to_string(twin);
    REQUIRE(netAddress_addHosts(list.data(), list.size()) == 1);
    REQUIRE(netAddress_ofId(twin) == ip("10.184.7.7"));
    REQUIRE(netAddress_toId(ip("10.184.7.7")) == twin);

    netAddress_set(NET_ADDRESS_PRIVATE, "", 0);
    REQUIRE(netAddress_pc() == ip("10.184.255.2"));
}

TEST_CASE("Own addresses with a list", "[net_address]")
{
    const std::string list = "# my stations\r\n"
                             "44.1.2.4 2308093 # home\r\n"
                             "  44.1.2.5\t3112345\n"
                             "44.1.2.6\n"
                             "44.1.2.7 0\n"
                             "44.1.2.8 16777215\n"
                             "nonsense 5\n"
                             "44.1.2.9 7";

    netAddress_set(NET_ADDRESS_OWN, "44.1.2.3/24", OWN_ID);
    REQUIRE(netAddress_addHosts(list.data(), list.size()) == 3);
    REQUIRE(netAddress_pc() == ip("44.1.2.3"));
    REQUIRE(netAddress_radio() == ip("44.1.2.254"));
    REQUIRE(netAddress_mask() == 0xFFFFFF00);
    REQUIRE(netAddress_toId(ip("44.1.2.4")) == PEER_ID);
    REQUIRE(netAddress_toId(ip("44.1.2.5")) == FAR_ID);
    REQUIRE(netAddress_toId(ip("44.1.2.9")) == 7);
    REQUIRE(netAddress_toId(ip("44.1.2.6")) == 0);
    REQUIRE(netAddress_toId(ip("44.1.2.8")) == 0);
    REQUIRE(netAddress_ofId(PEER_ID) == ip("44.1.2.4"));
    REQUIRE(netAddress_ofId(12345) == NETCARD_IP(12345));

    // The radio makes room
    netAddress_set(NET_ADDRESS_OWN, "44.1.2.254/24", OWN_ID);
    REQUIRE(netAddress_radio() == ip("44.1.2.253"));
    REQUIRE(netAddress_toId(ip("44.1.2.4")) == 0); // The list is gone

    // No more than there is room for
    std::string many;
    for (int i = 0; i < 100; i++)
        many += "44.2.0." + std::to_string(i) + " " + std::to_string(i + 1)
              + "\n";
    REQUIRE(netAddress_addHosts(many.data(), many.size()) == NET_ADDRESS_HOSTS);
    netAddress_set(NET_ADDRESS_ID, "", OWN_ID);
}

TEST_CASE("Addresses a station by radio may use", "[net_address]")
{
    REQUIRE(netAddress_isOwn(ip("12.35.55.252"), OWN_ID, ""));
    REQUIRE(netAddress_isOwn(ip("10.184.55.252"), OWN_ID, ""));
    REQUIRE(netAddress_isOwn(ip("44.1.2.3"), OWN_ID, "44.1.2.3/24"));
    REQUIRE_FALSE(netAddress_isOwn(ip("44.1.2.4"), OWN_ID, "44.1.2.3/24"));
    REQUIRE_FALSE(netAddress_isOwn(ip("12.35.55.253"), OWN_ID, ""));
}

TEST_CASE("Packets change their addresses and stay valid", "[net_address]")
{
    static const char list[] = "44.1.2.4 2308093";

    netAddress_set(NET_ADDRESS_OWN, "44.1.2.3/24", OWN_ID);
    REQUIRE(netAddress_addHosts(list, sizeof(list) - 1) == 1);

    for (int i = 0; i < 256; i++) {
        for (const uint8_t protocol : { TCP, UDP, ICMP }) {
            const auto cable = packet(protocol, ip("44.1.2.3"), ip("44.1.2.4"),
                                      bytes(24 + (i % 5), i));
            auto p = cable;
            netAddress_toAir(p.data(), p.size());
            REQUIRE(get32(&p[12]) == NETCARD_IP(OWN_ID));
            REQUIRE(get32(&p[16]) == NETCARD_IP(PEER_ID));
            REQUIRE(inet_checksum(p.data(), 20) == 0);
            if (protocol != ICMP)
                REQUIRE(transport(p) == 0);

            netAddress_toCable(p.data(), p.size());
            REQUIRE(get32(&p[12]) == ip("44.1.2.3"));
            REQUIRE(get32(&p[16]) == ip("44.1.2.4"));
            REQUIRE(inet_checksum(p.data(), 20) == 0);
            if (protocol != ICMP)
                REQUIRE(transport(p) == 0);
            REQUIRE(p.size() == cable.size());
        }
    }

    // An error about a packet of the PC, as another radio sends it
    auto inside = packet(UDP, NETCARD_IP(OWN_ID), NETCARD_IP(PEER_ID),
                         bytes(8, 1));
    std::vector<uint8_t> message = { 3, 3, 0, 0, 0, 0, 0, 0 };
    message.insert(message.end(), inside.begin(), inside.end());
    auto error = packet(ICMP, NETCARD_IP(PEER_ID), NETCARD_IP(OWN_ID), message);
    netAddress_toCable(error.data(), error.size());
    REQUIRE(inet_checksum(&error[20], error.size() - 20) == 0);
    REQUIRE(inet_checksum(&error[28], 20) == 0);
    REQUIRE(get32(&error[28 + 12]) == ip("44.1.2.3"));
    REQUIRE(get32(&error[28 + 16]) == ip("44.1.2.4"));

    // A later fragment has no checksum of its own to change
    auto part = packet(UDP, ip("44.1.2.3"), ip("44.1.2.4"), bytes(24, 9));
    put16(&part[6], 60);
    put16(&part[10], 0);
    put16(&part[10], inet_checksum(part.data(), 20));
    const std::vector<uint8_t> payload(part.begin() + 20, part.end());
    netAddress_toAir(part.data(), part.size());
    REQUIRE(payload == std::vector<uint8_t>(part.begin() + 20, part.end()));

    // No checksum stays none, and a short packet is not read past its end
    auto none = packet(UDP, ip("44.1.2.3"), ip("44.1.2.4"), bytes(8, 9));
    put16(&none[26], 0);
    netAddress_toAir(none.data(), none.size());
    REQUIRE(none[26] == 0);
    REQUIRE(none[27] == 0);
    std::vector<uint8_t> cut(none.begin(), none.begin() + 24);
    netAddress_toCable(cut.data(), cut.size());
    netAddress_set(NET_ADDRESS_ID, "", OWN_ID);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <random>
#include <vector>

#include "core/netcard.h"
#include "core/net_address.h"
#include "core/settings.h"

using Bytes = std::vector<uint8_t>;

static constexpr uint32_t OWN_ID = 2308092;     // 12.35.55.252
static constexpr uint32_t PC_IP = 0x0C000000 | OWN_ID;
static constexpr uint32_t PEER_IP = 0x0C2337FD; // 12.35.55.253
static constexpr uint32_t RADIO_IP = 0x0CFFFF01;
static constexpr uint8_t RADIO_MAC[6] = { 2, 0, 0, 0, 0, 1 };
static const Bytes PC_MAC = { 2, 0, 0, 0, 0, 2 };

static void put(Bytes &b, const uint32_t value, const int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        b.push_back(value >> (8 * i));
}

static uint32_t get(const uint8_t *p, const int bytes)
{
    uint32_t value = 0;
    for (int i = 0; i < bytes; i++)
        value = (value << 8) | p[i];
    return value;
}

/// Ones' complement sum: 0xFFFF over data that holds a right checksum.
static uint32_t sum(const uint8_t *p, const size_t len)
{
    uint32_t s = 0;
    for (size_t i = 0; i < len; i++)
        s += (i % 2) ? p[i] : (p[i] << 8);
    while (s >> 16)
        s = (s & 0xFFFF) + (s >> 16);
    return s;
}

static Bytes ethernet(const uint16_t type, const Bytes &payload)
{
    Bytes f(6, 0xFF);
    f.insert(f.end(), PC_MAC.begin(), PC_MAC.end());
    put(f, type, 2);
    f.insert(f.end(), payload.begin(), payload.end());
    return f;
}

static Bytes ipPacket(const uint32_t src, const uint32_t dst,
                      const uint8_t protocol, const Bytes &payload,
                      const uint16_t fragment = 0)
{
    Bytes p = { 0x45, 0 };
    put(p, 20 + payload.size(), 2);
    put(p, 1, 2);
    put(p, fragment, 2);
    put(p, (64 << 8) | protocol, 2);
    put(p, 0, 2);
    put(p, src, 4);
    put(p, dst, 4);
    const uint32_t c = 0xFFFF - sum(p.data(), 20);
    p[10] = c >> 8;
    p[11] = c;
    p.insert(p.end(), payload.begin(), payload.end());
    return p;
}

static Bytes udp(const uint16_t from, const uint16_t to, const Bytes &data)
{
    Bytes u;
    put(u, from, 2);
    put(u, to, 2);
    put(u, 8 + data.size(), 2);
    put(u, 0, 2);
    u.insert(u.end(), data.begin(), data.end());
    return u;
}

static Bytes ping(const size_t len)
{
    Bytes p(len, 0x5A);
    p[0] = 8;
    p[1] = p[2] = p[3] = 0;
    const uint32_t c = 0xFFFF - sum(p.data(), len);
    p[2] = c >> 8;
    p[3] = c;
    return p;
}

static Bytes arp(const uint32_t sender, const uint32_t wanted)
{
    Bytes a = { 0, 1, 8, 0, 6, 4, 0, 1 };
    a.insert(a.end(), PC_MAC.begin(), PC_MAC.end());
    put(a, sender, 4);
    a.insert(a.end(), 6, 0);
    put(a, wanted, 4);
    return a;
}

struct Card {
    struct netcard net;
    uint8_t answer[NETCARD_FRAME_MAX];
    struct netcardResult result;
    Bytes last; ///< The result points into it.

    explicit Card(const uint32_t ownId = OWN_ID)
    {
        netAddress_set(NET_ADDRESS_ID, "", ownId);
        netcard_init(&net, ownId, RADIO_MAC);
    }

    enum netcardAction give(const Bytes &frame)
    {
        last = frame;
        last.shrink_to_fit();
        result = netcard_fromPc(&net, last.data(), last.size(), answer);
        return result.action;
    }

    enum netcardAction giveIp(const Bytes &packet)
    {
        return give(ethernet(0x0800, packet));
    }

    /// The answer is a frame to the PC with a right IP header.
    const uint8_t *answeredIp() const
    {
        REQUIRE(result.action == NETCARD_REPLY);
        REQUIRE(result.len >= 60);
        REQUIRE(memcmp(answer, PC_MAC.data(), 6) == 0);
        REQUIRE(memcmp(answer + 6, RADIO_MAC, 6) == 0);
        REQUIRE(get(answer + 12, 2) == 0x0800);
        REQUIRE(sum(answer + 14, 20) == 0xFFFF);
        REQUIRE(get(answer + 26, 4) == RADIO_IP);
        return answer + 14;
    }
};

TEST_CASE("Network card answers ARP for radios only", "[netcard]")
{
    Card card;

    for (uint32_t ip : { RADIO_IP, PEER_IP }) {
        REQUIRE(card.give(ethernet(0x0806, arp(PC_IP, ip))) == NETCARD_REPLY);
        REQUIRE(card.result.len == 60);
        const uint8_t *a = card.answer + 14;
        REQUIRE(get(a + 6, 2) == 2);
        REQUIRE(memcmp(a + 8, RADIO_MAC, 6) == 0);
        REQUIRE(get(a + 14, 4) == ip);
        REQUIRE(memcmp(a + 18, PC_MAC.data(), 6) == 0);
        REQUIRE(get(a + 24, 4) == PC_IP);
    }

    // Is my address free? Other networks, broadcast, all call, no radio
    for (uint32_t ip :
         { PC_IP, 0xC0A80001u, 0x0CFFFFFFu, 0x0C000000u, 0x0CFFFCE0u })
        REQUIRE(card.give(ethernet(0x0806, arp(0, ip))) == NETCARD_DROP);
}

static Bytes dhcp(const uint8_t type, const uint32_t wanted,
                  const uint32_t server = 0, const uint32_t current = 0)
{
    Bytes m = { 1, 1, 6, 0, 0xDE, 0xAD, 0xBE, 0xEF, 0, 0, 0x80, 0 };
    put(m, current, 4);
    m.insert(m.end(), 12, 0);
    m.insert(m.end(), PC_MAC.begin(), PC_MAC.end());
    m.resize(236, 0);
    put(m, 0x63825363, 4);
    m.insert(m.end(), { 0, 53, 1, type });
    if (wanted != 0) {
        m.insert(m.end(), { 50, 4 });
        put(m, wanted, 4);
    }
    if (server != 0) {
        m.insert(m.end(), { 54, 4 });
        put(m, server, 4);
    }
    m.push_back(255);
    return ipPacket(current, 0xFFFFFFFF, 17, udp(68, 67, m));
}

/// Value of an option of the answer, 0 if it is not there.
static uint32_t option(const Card &card, const uint8_t code)
{
    const uint8_t *p = card.answer + NETCARD_UDP_OFFSET + 240;
    while (*p != 255) {
        if (*p == code)
            return get(p + 2, p[1]);
        p += 2 + p[1];
    }
    return 0;
}

TEST_CASE("Network card gives the PC its address", "[netcard]")
{
    Card card;
    const uint8_t *msg = card.answer + NETCARD_UDP_OFFSET;

    REQUIRE(card.giveIp(dhcp(1, 0)) == NETCARD_REPLY);
    const uint8_t *ip = card.answeredIp();
    REQUIRE(get(ip + 16, 4) == 0xFFFFFFFF);
    REQUIRE(get(ip + 20, 4) == ((67 << 16) | 68));
    REQUIRE(msg[0] == 2);
    REQUIRE(get(msg + 4, 4) == 0xDEADBEEF);
    REQUIRE(get(msg + 16, 4) == PC_IP);
    REQUIRE(memcmp(msg + 28, PC_MAC.data(), 6) == 0);
    REQUIRE(option(card, 53) == 2);
    REQUIRE(option(card, 54) == RADIO_IP);
    REQUIRE(option(card, 1) == 0xFF000000);
    REQUIRE(option(card, 26) == NETCARD_MTU);
    REQUIRE(option(card, 3) == 0); // No router: no Internet traffic here
    REQUIRE(option(card, 6) == 0);

    REQUIRE(card.giveIp(dhcp(3, PC_IP, RADIO_IP)) == NETCARD_REPLY);
    REQUIRE(option(card, 53) == 5);
    REQUIRE(get(msg + 16, 4) == PC_IP);

    // Renewal; an address of another network; another server's client
    REQUIRE(card.giveIp(dhcp(3, 0, 0, PC_IP)) == NETCARD_REPLY);
    REQUIRE(option(card, 53) == 5);
    REQUIRE(card.giveIp(dhcp(3, 0xC0A80005)) == NETCARD_REPLY);
    REQUIRE(option(card, 53) == 6);
    REQUIRE(get(msg + 16, 4) == 0);
    REQUIRE(card.giveIp(dhcp(3, PC_IP, 0xC0A80001)) == NETCARD_DROP);
    REQUIRE(card.giveIp(dhcp(7, 0)) == NETCARD_DROP);

    Card noId(0);
    REQUIRE(noId.giveIp(dhcp(1, 0)) == NETCARD_REPLY);
    REQUIRE(get(noId.answer + NETCARD_UDP_OFFSET + 16, 4) == 0x0CFFFF02);
}

TEST_CASE("Network card gives the PC a private address", "[netcard]")
{
    static constexpr uint32_t RADIO = 0x0AB8FF01; // 10.184.255.1
    Card card;
    const uint8_t *msg = card.answer + NETCARD_UDP_OFFSET;

    netAddress_set(NET_ADDRESS_PRIVATE, "", OWN_ID);
    const uint32_t pc = 0x0AB80000 | (OWN_ID & 0xFFFF);
    REQUIRE(card.giveIp(dhcp(1, 0)) == NETCARD_REPLY);
    REQUIRE(get(card.answer + 26, 4) == RADIO);
    REQUIRE(get(msg + 16, 4) == pc);
    REQUIRE(option(card, 54) == RADIO);
    REQUIRE(option(card, 1) == 0xFFFF0000); // Not all of 10.x
    REQUIRE(option(card, 3) == 0);
    // It renews what it had before the setting was changed
    REQUIRE(card.giveIp(dhcp(3, PC_IP)) == NETCARD_REPLY);
    REQUIRE(option(card, 53) == 6);

    REQUIRE(card.give(ethernet(0x0806, arp(pc, 0x0A000001))) == NETCARD_DROP);
    REQUIRE(card.give(ethernet(0x0806, arp(pc, 0x0AB80005)))
            == NETCARD_REPLY);
    netAddress_set(NET_ADDRESS_ID, "", OWN_ID);
}

TEST_CASE("Network card answers a ping to the radio", "[netcard]")
{
    Card card;
    const Bytes echo = ping(64);

    REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 1, echo)) == NETCARD_REPLY);
    const uint8_t *ip = card.answeredIp();
    REQUIRE(get(ip + 16, 4) == PC_IP);
    REQUIRE(ip[20] == 0);
    REQUIRE(sum(ip + 20, 64) == 0xFFFF);
    REQUIRE(memcmp(ip + 24, echo.data() + 4, 60) == 0);
}

TEST_CASE("Network card passes packets for the radio's services", "[netcard]")
{
    Card card;
    uint8_t out[NETCARD_FRAME_MAX] = {};
    const Bytes packet = ipPacket(PC_IP, RADIO_IP, 17,
                                  udp(5555, 7, { 1, 2, 3 }));

    REQUIRE(card.giveIp(packet) == NETCARD_UDP);
    REQUIRE(card.result.len == 3);
    REQUIRE(card.result.data[2] == 3);
    REQUIRE(card.result.srcIp == PC_IP);
    REQUIRE(card.result.srcPort == 5555);
    REQUIRE(card.result.dstPort == 7);
    REQUIRE(card.result.packetLen == packet.size());

    REQUIRE(netcard_udp(&card.net, out, PC_IP, 5555, 7, 100) == 142);
    REQUIRE(get(out + 30, 4) == PC_IP);
    REQUIRE(get(out + 34, 4) == ((7 << 16) | 5555));
    REQUIRE(get(out + 38, 2) == 108);

    const Bytes segment(20, 1);
    REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 6, segment)) == NETCARD_TCP);
    REQUIRE(Bytes(card.result.data, card.result.data + card.result.len)
            == segment);
    REQUIRE(netcard_tcp(&card.net, out, PC_IP, 0) == 0);
    REQUIRE(netcard_tcp(&card.net, out, PC_IP, 30) == 64);
    REQUIRE(out[23] == 6);

    SECTION("Only from the PC, but for the host link")
    {
        REQUIRE(card.giveIp(ipPacket(0xC0A80005, RADIO_IP, 17, udp(1, 7, {})))
                == NETCARD_DROP);
        REQUIRE(card.giveIp(ipPacket(0xC0A80005, RADIO_IP, 6, segment))
                == NETCARD_DROP);
        REQUIRE(card.giveIp(ipPacket(0xC0A80005, RADIO_IP, 17,
                                     udp(1, NETCARD_HOSTLINK_PORT, {})))
                == NETCARD_UDP);
    }
    SECTION("Not to a broadcast, nor a fragment")
    {
        REQUIRE(card.giveIp(ipPacket(PC_IP, 0xFFFFFFFF, 17, udp(1, 7, {})))
                == NETCARD_DROP);
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 17, udp(1, 7, {}),
                                     0x2000))
                == NETCARD_DROP);
    }
    SECTION("Not with a wrong length or checksum")
    {
        Bytes bad = udp(1, 7, { 0 });
        bad[5] = 200;
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 17, bad))
                == NETCARD_DROP);
        bad = udp(1, 7, { 1, 2, 3 });
        bad[6] = 0x12;
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 17, bad))
                == NETCARD_DROP);
        Bytes pseudo;
        put(pseudo, PC_IP, 4);
        put(pseudo, RADIO_IP, 4);
        put(pseudo, 17, 2);
        put(pseudo, bad.size(), 2);
        bad[6] = 0;
        Bytes all = pseudo;
        all.insert(all.end(), bad.begin(), bad.end());
        all.push_back(0);
        const uint32_t c = 0xFFFF - sum(all.data(), all.size());
        bad[6] = c >> 8;
        bad[7] = c;
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 17, bad)) == NETCARD_UDP);
    }
}

TEST_CASE("Network card sends ICMP errors as a router does", "[netcard]")
{
    Card card;
    const Bytes unknown = ipPacket(PC_IP, RADIO_IP, 47, Bytes(30, 1));

    SECTION("An unknown protocol")
    {
        REQUIRE(card.giveIp(unknown) == NETCARD_REPLY);
        const uint8_t *ip = card.answeredIp();
        REQUIRE(get(ip + 20, 2) == 0x0302);
        REQUIRE(sum(ip + 20, 36) == 0xFFFF);
        REQUIRE(memcmp(ip + 28, unknown.data(), 28) == 0);
    }
    SECTION("The time to live is over, so that traceroute sees the radio")
    {
        Bytes packet = ipPacket(PC_IP, PEER_IP, 17, udp(1, 33434, { 0 }));
        packet[8] = 1; // One's complement: 63 less here, more there
        const uint32_t c = 0xFFFF
                         - sum((packet[10] = packet[11] = 0, packet.data()),
                               20);
        packet[10] = c >> 8;
        packet[11] = c;
        REQUIRE(card.giveIp(packet) == NETCARD_REPLY);
        const uint8_t *ip = card.answeredIp();
        REQUIRE(get(ip + 20, 2) == 0x0B00);
        REQUIRE(get(ip + 24, 4) == 0);
    }
    SECTION("A packet passed on has one hop less")
    {
        const Bytes packet = ipPacket(PC_IP, PEER_IP, 17, udp(1, 2, { 0 }));
        uint8_t out[NETCARD_MTU];
        REQUIRE(card.giveIp(packet) == NETCARD_SEND);
        REQUIRE(netcard_fragment(card.result.data, card.result.len, 0, out)
                == packet.size());
        REQUIRE(out[8] == 63);
        REQUIRE(sum(out, 20) == 0xFFFF);
    }
    SECTION("Never to a broadcast, about one, or cut short")
    {
        for (uint32_t src : { 0u, 0xFFFFFFFFu, 0xE0000001u, 0x7F000001u })
            REQUIRE(card.giveIp(ipPacket(src, RADIO_IP, 47, Bytes(30)))
                    == NETCARD_DROP);
        REQUIRE(card.giveIp(ipPacket(PC_IP, 0xFFFFFFFF, 47, Bytes(30)))
                == NETCARD_DROP);
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 1, Bytes(7)))
                == NETCARD_DROP);
    }
    SECTION("Not too many")
    {
        for (int i = 0; i < NETCARD_ERRORS; i++)
            REQUIRE(card.giveIp(unknown) == NETCARD_REPLY);
        REQUIRE(card.giveIp(unknown) == NETCARD_DROP);
        netcard_tick(&card.net, 999);
        REQUIRE(card.giveIp(unknown) == NETCARD_DROP);
        netcard_tick(&card.net, 1000);
        REQUIRE(card.giveIp(unknown) == NETCARD_REPLY);
        // A ping is no error
        REQUIRE(card.giveIp(ipPacket(PC_IP, RADIO_IP, 1, ping(8)))
                == NETCARD_REPLY);
    }
}

TEST_CASE("Network card sends only packets to single radios", "[netcard]")
{
    Card card;
    const Bytes packet = ipPacket(PC_IP, PEER_IP, 1, ping(480));

    REQUIRE(packet.size() == NETCARD_MTU);
    REQUIRE(card.giveIp(packet) == NETCARD_SEND);
    REQUIRE(card.result.dst == (PEER_IP & 0xFFFFFF));
    REQUIRE(Bytes(card.result.data, card.result.data + card.result.len)
            == packet);

    // Ethernet padding is not part of a short packet
    Bytes padded = ethernet(0x0800,
                            ipPacket(PC_IP, PEER_IP, 17, udp(1, 2, {})));
    padded.resize(60, 0);
    REQUIRE(card.give(padded) == NETCARD_SEND);
    REQUIRE(card.result.len == 28);

    // Broadcasts, all call, own address, other networks, multicast
    for (uint32_t dst : { 0xFFFFFFFFu, 0x0CFFFFFFu, 0x0CFFFFFEu, 0x0C000000u,
                          PC_IP, 0x08080808u, 0xE00000FBu, 0x0CFFFF02u })
        REQUIRE(card.giveIp(ipPacket(PC_IP, dst, 17, udp(1, 2, {})))
                == NETCARD_DROP);

    // Another sender address, a broken header, IPv6
    REQUIRE(card.giveIp(ipPacket(0xC0A80005, PEER_IP, 17, udp(1, 2, {})))
            == NETCARD_DROP);
    Bytes broken = packet;
    broken[10] ^= 1;
    REQUIRE(card.giveIp(broken) == NETCARD_DROP);
    REQUIRE(card.give(ethernet(0x86DD, packet)) == NETCARD_DROP);

    Card noId(0);
    REQUIRE(noId.giveIp(ipPacket(0x0CFFFF02, PEER_IP, 17, udp(1, 2, {})))
            == NETCARD_DROP);
}

TEST_CASE("Network card splits long packets", "[netcard]")
{
    Card card;
    uint8_t out[NETCARD_MTU];

    for (size_t size : { 480, 481, 960, 961, 1480 }) {
        for (uint16_t field : { 0x0000, 0x2010 }) {
            Bytes data(size);
            for (size_t i = 0; i < size; i++)
                data[i] = i * 7;
            const Bytes packet = ipPacket(PC_IP, PEER_IP, 17, data, field);
            REQUIRE(card.giveIp(packet) == NETCARD_SEND);

            // Put together again as the other end does
            Bytes whole(size);
            size_t got = 0;
            size_t i = 0;
            while (size_t len = netcard_fragment(card.result.data,
                                                 card.result.len, i, out)) {
                REQUIRE(len <= NETCARD_MTU);
                REQUIRE(len
                        == netcard_fragment(card.result.data, card.result.len,
                                            i, nullptr));
                REQUIRE(get(out + 2, 2) == len);
                REQUIRE(sum(out, 20) == 0xFFFF);
                REQUIRE(get(out + 4, 2) == get(packet.data() + 4, 2));
                const size_t at =
                    ((get(out + 6, 2) & 0x1FFF) - (field & 0x1FFF)) * 8;
                REQUIRE(at == got);
                memcpy(whole.data() + at, out + 20, len - 20);
                got += len - 20;
                const bool more = (get(out + 6, 2) & 0x2000) != 0;
                REQUIRE(more == ((got < size) || (field != 0)));
                i++;
            }
            REQUIRE(got == size);
            REQUIRE(i == ((size + 479) / 480));
            REQUIRE(whole == data);
        }
    }
}

TEST_CASE("Network card tells why a packet is not sent", "[netcard]")
{
    Card card;
    const Bytes big = ipPacket(PC_IP, PEER_IP, 1, ping(481), 0x4000);

    REQUIRE(card.giveIp(big) == NETCARD_REPLY);
    const uint8_t *ip = card.answeredIp();
    REQUIRE(get(ip + 20, 2) == 0x0304);
    REQUIRE(get(ip + 26, 2) == NETCARD_MTU);
    REQUIRE(sum(ip + 20, 36) == 0xFFFF);
    REQUIRE(memcmp(ip + 28, big.data(), 28) == 0);

    uint8_t out[NETCARD_FRAME_MAX];
    const Bytes echo = ipPacket(PC_IP, PEER_IP, 1, ping(64));
    REQUIRE(netcard_refuse(&card.net, echo.data(), echo.size(),
                           NETCARD_PROHIBITED, out)
            == (14 + 20 + 36));
    REQUIRE(out[35] == 13);

    // No error about an error, nor about a later fragment
    Bytes error = ping(64);
    error[0] = 3;
    const Bytes icmp = ipPacket(PC_IP, PEER_IP, 1, error);
    REQUIRE(netcard_refuse(&card.net, icmp.data(), icmp.size(),
                           NETCARD_PROHIBITED, out)
            == 0);
    const Bytes later = ipPacket(PC_IP, PEER_IP, 17, Bytes(64), 0x0010);
    REQUIRE(netcard_refuse(&card.net, later.data(), later.size(),
                           NETCARD_PROHIBITED, out)
            == 0);
}

TEST_CASE("Network card hands received packets to the PC", "[netcard]")
{
    Card card;
    uint8_t out[NETCARD_FRAME_MAX];
    card.giveIp(ipPacket(PC_IP, PEER_IP, 1, ping(64)));

    const Bytes packet = ipPacket(PEER_IP, PC_IP, 1, ping(64));
    REQUIRE(netcard_fromRadio(&card.net, packet.data(), packet.size(), out)
            == (14 + packet.size()));
    REQUIRE(memcmp(out, PC_MAC.data(), 6) == 0);
    REQUIRE(memcmp(out + 14, packet.data(), packet.size()) == 0);

    // From outside the radio network, or as if from ourselves: forged
    for (uint32_t src : { 0xC0A80001u, PC_IP, RADIO_IP }) {
        const Bytes forged = ipPacket(src, PC_IP, 1, ping(64));
        REQUIRE(netcard_fromRadio(&card.net, forged.data(), forged.size(), out)
                == 0);
    }
    REQUIRE(netcard_fromRadio(&card.net, packet.data(), 30, out) == 0);
}

TEST_CASE("Network card stays inside damaged frames", "[netcard]")
{
    Card card;
    std::mt19937 rng(1);
    const std::vector<Bytes> frames = {
        ethernet(0x0806, arp(PC_IP, PEER_IP)),
        ethernet(0x0800, dhcp(3, PC_IP, RADIO_IP)),
        ethernet(0x0800, ipPacket(PC_IP, RADIO_IP, 1, ping(64))),
        ethernet(0x0800, ipPacket(PC_IP, PEER_IP, 1, ping(600), 0x4000)),
    };

    for (int run = 0; run < 40000; run++) {
        const Bytes &from = frames[run % frames.size()];
        // A copy of its exact size, so that the sanitizer sees an overrun
        Bytes frame(from.begin(), from.begin() + (rng() % (from.size() + 1)));
        for (int i = 0; (i < 2) && (frame.size() > 34); i++)
            frame[34 + (rng() % (frame.size() - 34))] = rng();
        frame.shrink_to_fit();

        // Keep the IP header right, so that the payload is looked at
        if ((frame.size() > 34) && (frame[12] == 8) && (frame[13] == 0)) {
            const size_t len = frame.size() - 14;
            frame[16] = len >> 8;
            frame[17] = len;
            frame[24] = frame[25] = 0;
            const uint32_t c = 0xFFFF - sum(frame.data() + 14, 20);
            frame[24] = c >> 8;
            frame[25] = c;
        }

        card.give(frame);
        if (card.result.action == NETCARD_REPLY)
            REQUIRE(card.result.len <= NETCARD_FRAME_MAX);
        else if (card.result.action != NETCARD_DROP)
            REQUIRE((card.result.data + card.result.len)
                    <= (card.last.data() + card.last.size()));
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "core/cps.h"
#include "core/hostlink_net.h"
#include "core/inet.h"
#include "core/ip_packet.h"
#include "core/net_address.h"
#include "core/net_overview.h"
#include "core/net_socket.h"
#include "core/net_talk.h"
#include "core/netcard.h"
#include "core/remote_status.h"
#include "core/settings.h"
#include "core/tcp.h"
#include "interfaces/cps_io.h"
#include "protocols/data/dmr_icmp.h"

#include "air_channel.hpp"

static constexpr uint32_t OWN = 2308093;
static constexpr uint32_t SECOND = 2308099;
static constexpr uint32_t OTHER = 2308094;
static constexpr uint32_t RADIO_IP = 0x0AB8FF01; ///< 10.184.255.1
static constexpr uint16_t CLIENT = 41000;

using Bytes = std::vector<uint8_t>;

static AirChannel *channel = nullptr;

extern "C" bool __wrap_rtx_channelQuiet()
{
    return !channel->busy();
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

static uint16_t get16(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static void put(Bytes &to, const uint32_t value, int bytes)
{
    while (bytes-- > 0)
        to.push_back(value >> (8 * bytes));
}

static uint16_t tcpSum(const uint32_t from, const uint32_t to, const Bytes &seg)
{
    Bytes all;
    put(all, from, 4);
    put(all, to, 4);
    put(all, 6, 2);
    put(all, seg.size(), 2);
    all.insert(all.end(), seg.begin(), seg.end());
    return inet_fold(inet_sum(0, all.data(), all.size()));
}

/// A segment with its checksum, for the addresses given.
static Bytes segment(const uint32_t from, const uint32_t to,
                     const uint16_t srcPort, const uint16_t dstPort,
                     const uint32_t seq, const uint32_t ack,
                     const uint8_t flags, const std::string &data)
{
    Bytes s;
    put(s, srcPort, 2);
    put(s, dstPort, 2);
    put(s, seq, 4);
    put(s, ack, 4);
    put(s, 0x5000 | flags, 2);
    put(s, 8000, 2);
    put(s, 0, 4);
    s.insert(s.end(), data.begin(), data.end());
    const uint16_t sum = tcpSum(from, to, s);
    s[16] = sum >> 8;
    s[17] = sum & 0xFF;
    return s;
}

/// A codeplug without contacts, never the emulator's own.
static void openCodeplug()
{
    static bool opened = false;
    char dir[] = "/tmp/net_share_XXXXXX";

    if (opened)
        return;
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    std::string cps = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create(&cps[0]) == 0);
    REQUIRE(cps_open(&cps[0]) == 0);
    opened = true;
}

/**
 * The radio between its PC on the cable and a channel with another station.
 */
struct World {
    AirChannel air;
    std::vector<Bytes> atPc;                   ///< IP packets the PC got.
    std::vector<struct dmrDataPacket> atOther; ///< What the station heard.
    const bool usb;

    World(const bool usbOpen, const uint8_t choice) : usb(usbOpen)
    {
        openCodeplug();
        channel = &air;
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        state.settings.netAirId = SECOND;
        state.settings.netAirUsb = choice;
        state.settings.netServices = NET_SERVICES_TEST;
        state.settings.netAir = 1;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirTime = SCRIPT_TX_10S;
        state.settings.dmrPingReply = 1;
        state.settings.usbNetTx = NETBRIDGE_TX_ON;
        state.settings.sqlDbm = 1; // Over what the emulator's radio says
        state.channel.mode = OPMODE_DMR;
        state.channel.rx_only = false;
        state.txDisable = false;
        AirChannel::jammed = false;
        AirChannel::transmitting = false;
        AirChannel::now += 600000;
        air.heard = [this](const struct dmrDataPacket &pkt) {
            atOther.push_back(pkt);
        };

        static const uint8_t mac[] = { 2, 0, 0, 0, 0, 1 };
        if (usb)
            REQUIRE(netbridge_start(OWN, mac) == 0);
        run(100);
    }

    ~World()
    {
        state.settings.netAir = 0;
        state.settings.netServices = 0;
        state.settings.netChat = 0;
        state.settings.remoteStatus = 0;
        if (usb)
            netbridge_stop();
        run(100);
        channel = nullptr;
    }

    void step()
    {
        uint8_t frame[NETCARD_FRAME_MAX];
        size_t len;

        air.step();
        while (usb && ((len = netbridge_poll(frame, AirChannel::now)) != 0))
            atPc.emplace_back(frame + 14, frame + len);
    }

    void run(const uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += AirChannel::STEP_MS)
            step();
    }

    /// The other station sends, and the channel is watched for a while.
    void fromOther(const struct dmrDataPacket &pkt, const uint32_t ms = 15000)
    {
        for (int i = 0; (i < 1000) && !air.send(pkt); i++)
            step();
        run(ms);
    }

    /// The PC sends an IP packet over the cable.
    void fromPc(const uint8_t *ip, const size_t len)
    {
        Bytes frame = { 2, 0, 0, 0, 0, 1, 2, 0, 0, 0, 0, 2, 8, 0 };
        uint8_t answer[NETCARD_FRAME_MAX];

        frame.insert(frame.end(), ip, ip + len);
        const size_t size = netbridge_fromPc(frame.data(), frame.size(),
                                             answer);
        if (size != 0)
            atPc.emplace_back(answer + 14, answer + size);
    }
};

static struct dmrDataPacket udp(const uint32_t to, const uint16_t port,
                                const std::string &text,
                                const uint16_t srcPort = CLIENT)
{
    struct dmrDataPacket pkt = {};
    memcpy(pkt.data + IP_PACKET_HEADER + IP_PACKET_UDP_HEADER, text.data(),
           text.size());
    ipPacket_finishUdp(&pkt, OTHER, NETCARD_IP(to), port, srcPort, text.size());
    return pkt;
}

static struct dmrDataPacket tcp(const uint32_t to, const Bytes &seg)
{
    struct dmrDataPacket pkt = {};
    memcpy(pkt.data + IP_PACKET_HEADER, seg.data(), seg.size());
    ipPacket_finish(&pkt, OTHER, NETCARD_IP(to), IP_PROTO_TCP, seg.size());
    return pkt;
}

static struct dmrDataPacket syn(const uint32_t to, const uint16_t port)
{
    return tcp(to, segment(NETCARD_IP(OTHER), NETCARD_IP(to), CLIENT, port,
                           1000, 0, 2, ""));
}

static struct dmrDataPacket ping(const uint32_t to)
{
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 7, 1 };
    struct dmrDataPacket pkt = {};
    dmrIcmp_request(&pkt, OTHER, to, &echo, 32);
    return pkt;
}

static struct dmrDataPacket fragment(const uint32_t to)
{
    struct dmrDataPacket pkt = udp(to, 7, "first part");
    pkt.data[6] = 0x20;
    pkt.data[10] = 0;
    pkt.data[11] = 0;
    const uint16_t sum = inet_checksum(pkt.data, IP_PACKET_HEADER);
    pkt.data[10] = sum >> 8;
    pkt.data[11] = sum & 0xFF;
    return pkt;
}

/// Who gets a packet, and so may answer it.
enum Who { NOBODY, RADIO, PC, SILENCE = NOBODY };

static Who whoGets(World &w, const struct dmrDataPacket &pkt)
{
    w.atPc.clear();
    w.atOther.clear();
    // Before a connection repeats its first answer
    w.fromOther(pkt, 8000);

    // Never two answers: the radio's is sent, or the PC has the packet
    INFO("PC " << w.atPc.size() << ", radio " << w.atOther.size());
    REQUIRE((w.atPc.size() + w.atOther.size()) <= 1);
    if (!w.atOther.empty()) {
        const struct dmrDataPacket &answer = w.atOther[0];
        REQUIRE(answer.src == pkt.dst);
        REQUIRE(answer.dst == OTHER);
        REQUIRE(get32(answer.data + IP_PACKET_SRC) == NETCARD_IP(pkt.dst));
        REQUIRE(inet_checksum(answer.data, IP_PACKET_HEADER) == 0);
        return RADIO;
    }
    return w.atPc.empty() ? NOBODY : PC;
}

TEST_CASE("Who gets a packet by radio, in all combinations", "[net_share]")
{
    struct Row {
        const char *what;
        struct dmrDataPacket pkt;
        // USB Network closed: PC, Services, Second; then the same open
        Who who[6];
    };
    const Row rows[] = {
        { "page at the own ID",
          syn(OWN, 80),
          { RADIO, RADIO, NOBODY, PC, RADIO, PC } },
        { "page at the second ID",
          syn(SECOND, 80),
          { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
        { "echo at the own ID",
          udp(OWN, 7, "hi"),
          { RADIO, RADIO, NOBODY, PC, RADIO, PC } },
        { "echo at the second ID",
          udp(SECOND, 7, "hi"),
          { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
        { "ping of the own ID", ping(OWN), { RADIO, RADIO, RADIO, PC, PC, PC } },
        { "ping of the second ID",
          ping(SECOND),
          { NOBODY, NOBODY, RADIO, NOBODY, NOBODY, RADIO } },
        { "TCP port of the PC",
          syn(OWN, 8080),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "UDP port of the PC",
          udp(OWN, 5000, "x"),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "chargen, never by radio",
          syn(OWN, 19),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "command line, off",
          syn(OWN, 23),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "host link",
          udp(OWN, NETCARD_HOSTLINK_PORT, "RL"),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "an answer of an NTP server to the PC",
          udp(OWN, 123, "x", 123),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "a fragment",
          fragment(OWN),
          { SILENCE, SILENCE, SILENCE, PC, PC, PC } },
        { "a closed port of the second ID",
          syn(SECOND, 8080),
          { SILENCE, SILENCE, SILENCE, SILENCE, SILENCE, SILENCE } },
        { "another station",
          udp(OTHER + 1, 7, "x"),
          { SILENCE, SILENCE, SILENCE, SILENCE, SILENCE, SILENCE } },
    };

    for (const Row &row : rows) {
        for (int i = 0; i < 6; i++) {
            World w(i >= 3, i % 3);
            INFO(row.what << ", USB Network " << (i >= 3) << ", choice "
                          << (i % 3));
            REQUIRE(whoGets(w, row.pkt) == row.who[i]);
        }
    }
}

TEST_CASE("Sharing keeps the consent and the other rules", "[net_share]")
{
    World w(true, NET_AIR_USB_SERVICES);

    SECTION("Without Answer the PC has all")
    {
        state.settings.netAir = 0;
        w.run(100);
        REQUIRE(whoGets(w, syn(OWN, 80)) == PC);
    }
    SECTION("Without Answer the second ID is silent")
    {
        state.settings.netAirUsb = NET_AIR_USB_SECOND;
        state.settings.netAir = 0;
        w.run(100);
        REQUIRE(whoGets(w, syn(SECOND, 80)) == NOBODY);
    }
    SECTION("Without the services the PC has all")
    {
        state.settings.netServices = NET_SERVICES_OFF;
        w.run(100);
        REQUIRE(whoGets(w, syn(OWN, 80)) == PC);
    }
    SECTION("Only the ports of what is on")
    {
        state.settings.netServices = NET_SERVICES_WEB;
        w.run(100);
        REQUIRE(whoGets(w, udp(OWN, 7, "x")) == PC);
        REQUIRE(whoGets(w, syn(OWN, 80)) == RADIO);
    }
    SECTION("Who is no contact gets silence, not the PC")
    {
        state.settings.netAirKnown = 1;
        REQUIRE(whoGets(w, udp(OWN, 7, "x")) == NOBODY);
        REQUIRE(whoGets(w, udp(OWN, 5000, "x")) == PC);
    }
    SECTION("Not with TX disabled")
    {
        state.txDisable = true;
        REQUIRE(whoGets(w, udp(OWN, 7, "x")) == NOBODY);
    }
    SECTION("The share of time")
    {
        state.settings.netAirShare = SCRIPT_TX_1_PERCENT;
        for (int i = 0; i < 6; i++)
            w.fromOther(udp(OWN, 7, "hello"));
        // Three seconds of five minutes, and the last packet whole
        REQUIRE(w.air.sentMs <= (3000 + AirChannel::airtime(33 + 20)));
        REQUIRE(w.atPc.empty());
    }
    SECTION("Status by radio has its own consent")
    {
        const struct dmrDataPacket ask =
            udp(OWN, REMOTE_STATUS_PORT,
                std::string("RS\x00", 3) + std::string(64, 'n'));
        REQUIRE(whoGets(w, ask) == PC);
        state.settings.netAir = 0;
        state.settings.remoteStatus = REMOTE_STATUS_PLAIN;
        w.run(100);
        // Not a right question: silence, but never the PC
        REQUIRE(whoGets(w, ask) == NOBODY);
        REQUIRE(whoGets(w, syn(OWN, 80)) == PC);
    }
}

TEST_CASE("A second ID that is none leaves all to the PC", "[net_share]")
{
    World w(true, NET_AIR_USB_SECOND);

    for (const uint32_t id : { 0U, OWN, 16777215U }) {
        state.settings.netAirId = id;
        w.run(100);
        REQUIRE(netAir_id() == OWN);
        REQUIRE_FALSE(netAir_isSecond(id));
        REQUIRE(whoGets(w, syn(OWN, 80)) == PC);
        REQUIRE(whoGets(w, ping(OWN)) == PC);
    }
}

/// A TCP client that asks for a page and reads to the end.
struct Client {
    std::function<void(const Bytes &)> send;
    uint32_t self;
    uint32_t radio;
    std::string request;
    std::string got = "";
    uint32_t ack = 0;
    bool closed = false;

    void start()
    {
        say(1000, 2, "");
    }

    void say(const uint32_t seq, const uint8_t flags, const std::string &data)
    {
        send(segment(self, radio, CLIENT, 80, seq, ack, flags, data));
    }

    void take(const uint8_t *ip, const size_t len)
    {
        if ((ip[IP_PACKET_PROTO] != 6) || (get32(ip + IP_PACKET_SRC) != radio)
            || (get16(ip + 22) != CLIENT))
            return;
        const uint8_t *seg = ip + IP_PACKET_HEADER;
        const size_t size = std::min<size_t>(get16(ip + 2), len) - 20;
        const size_t header = (seg[12] >> 4) * 4;
        if (seg[13] & 2) {
            ack = get32(seg + 4) + 1;
            say(1001, 16, request);
            return;
        }
        if (get32(seg + 4) != ack)
            return;
        got.append((const char *)seg + header, size - header);
        ack += size - header;
        const bool fin = (seg[13] & 1) != 0;
        if (fin)
            ack++;
        if ((size > header) || fin)
            say(1001 + request.size(), fin ? 17 : 16, "");
        closed = closed || fin;
    }
};

TEST_CASE("A page over the cable and by radio at the same time", "[net_share]")
{
    for (const uint8_t choice : { NET_AIR_USB_SERVICES, NET_AIR_USB_SECOND }) {
        World w(true, choice);
        const uint32_t id = (choice == NET_AIR_USB_SECOND) ? SECOND : OWN;
        std::vector<struct dmrDataPacket> waiting;
        const uint32_t pcIp = netAddress_pc();
        REQUIRE(netAddress_radio() == RADIO_IP);

        Client far = {
            [&](const Bytes &seg) { waiting.push_back(tcp(id, seg)); },
            NETCARD_IP(OTHER), NETCARD_IP(id),
            "GET / HTTP/1.1\r\nHost: "
                + std::string((id == OWN) ? "12.35.55.253" : "12.35.56.3")
                + "\r\n\r\n"
        };
        Client near = { [&](const Bytes &seg) {
                           struct dmrDataPacket pkt = {};
                           memcpy(pkt.data + 20, seg.data(), seg.size());
                           ipPacket_finish(&pkt, 0, RADIO_IP, 6, seg.size());
                           pkt.data[12] = pcIp >> 24;
                           pkt.data[13] = pcIp >> 16;
                           pkt.data[14] = pcIp >> 8;
                           pkt.data[15] = pcIp;
                           pkt.data[10] = pkt.data[11] = 0;
                           const uint16_t sum = inet_checksum(pkt.data, 20);
                           pkt.data[10] = sum >> 8;
                           pkt.data[11] = sum & 0xFF;
                           w.fromPc(pkt.data, pkt.len);
                       },
                        pcIp, RADIO_IP,
                        "GET / HTTP/1.1\r\nHost: 10.184.255.1\r\n\r\n" };
        w.air.heard = [&](const struct dmrDataPacket &pkt) {
            REQUIRE(pkt.src == id);
            far.take(pkt.data, pkt.len);
        };
        far.start();
        near.start();
        uint32_t quietFor = 0;
        for (int i = 0; (i < 6000) && !(far.closed && near.closed); i++) {
            w.step();
            const std::vector<Bytes> packets = std::move(w.atPc);
            w.atPc.clear();
            for (const Bytes &ip : packets) {
                // None of the other connection
                REQUIRE(get32(ip.data() + IP_PACKET_SRC) == RADIO_IP);
                near.take(ip.data(), ip.size());
            }
            quietFor = w.air.busy() ? 0 : (quietFor + AirChannel::STEP_MS);
            if (!waiting.empty() && (quietFor >= 400)
                && w.air.send(waiting.front()))
                waiting.erase(waiting.begin());
        }
        INFO("choice " << (int)choice << " far " << far.got << " near "
                       << near.got);
        REQUIRE(far.closed);
        REQUIRE(near.closed);
        REQUIRE(far.got.find("HTTP/1.1 200 OK") == 0);
        REQUIRE(near.got.find("HTTP/1.1 200 OK") == 0);
        REQUIRE(w.air.sentByPc == 0);
    }
}

TEST_CASE("Connections of the PC go on while the radio shares its ID",
          "[net_share]")
{
    World w(true, NET_AIR_USB_SERVICES);
    struct dmrDataPacket pkt = {};
    const Bytes seg = segment(netAddress_pc(), netAddress_ofId(OTHER), 50000,
                              80, 1, 0, 2, "");

    // Out: to the page of the other station
    memcpy(pkt.data + 20, seg.data(), seg.size());
    ipPacket_finish(&pkt, 0, netAddress_ofId(OTHER), 6, seg.size());
    const uint32_t pc = netAddress_pc();
    for (int i = 0; i < 4; i++)
        pkt.data[12 + i] = pc >> (24 - (8 * i));
    pkt.data[10] = pkt.data[11] = 0;
    const uint16_t sum = inet_checksum(pkt.data, 20);
    pkt.data[10] = sum >> 8;
    pkt.data[11] = sum & 0xFF;
    w.fromPc(pkt.data, pkt.len);
    w.run(5000);
    REQUIRE(w.air.sentByPc == 1);
    REQUIRE(w.atOther.size() == 1);
    REQUIRE(w.atOther[0].src == OWN);
    REQUIRE(get32(w.atOther[0].data + 12) == NETCARD_IP(OWN));

    // And back, from port 80 to its own port
    REQUIRE(whoGets(w, tcp(OWN, segment(NETCARD_IP(OTHER), NETCARD_IP(OWN), 80,
                                        50000, 1, 2, 18, "")))
            == PC);
}

TEST_CASE("A service by radio goes on when USB Network opens", "[net_share]")
{
    static const uint8_t mac[] = { 2, 0, 0, 0, 0, 1 };

    for (const uint8_t choice : { NET_AIR_USB_PC, NET_AIR_USB_SERVICES }) {
        World w(false, choice);
        REQUIRE(whoGets(w, udp(OWN, 7, "x")) == RADIO);
        REQUIRE(netbridge_start(OWN, mac) == 0);
        w.run(100);
        REQUIRE(netAir_isUp() == (choice == NET_AIR_USB_SERVICES));
        w.atOther.clear();
        w.fromOther(udp(OWN, 7, "x"));
        REQUIRE(w.atOther.size() == ((choice == NET_AIR_USB_PC) ? 0 : 1));
        netbridge_stop();
        w.run(100);
        REQUIRE(whoGets(w, udp(OWN, 7, "x")) == RADIO);
    }
}

/// The value of a row of the list, "-" without one.
static std::string row(const std::string &wanted)
{
    char name[NET_OVERVIEW_TEXT];
    char value[NET_OVERVIEW_TEXT];

    for (uint8_t i = 0; netOverview_row(i, name, value) == 0; i++) {
        REQUIRE(strlen(name) > 0);
        // Only a heading has none
        REQUIRE((strlen(value) == 0) == (name[strlen(name) - 1] == ':'));
        if (wanted == name)
            return value;
    }
    return "-";
}

TEST_CASE("The list of all addresses", "[net_share]")
{
    SECTION("As delivered, but for the ID")
    {
        World w(false, NET_AIR_USB_PC);
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        w.run(100);
        REQUIRE(row("Radio") == "10.184.255.1");
        REQUIRE(row("PC") == "10.184.55.253");
        REQUIRE(row("Own ID") == "12.35.55.253");
        REQUIRE(row("2nd ID") == "-");
        REQUIRE(row("Answers") == "Nobody");
        REQUIRE(row("12.ID") == "12.35.55.253");
        REQUIRE(row("Own") == "-");
        REQUIRE(row("Web page 80") == "Off");
        REQUIRE(row("Ping") == "Nobody");

        state.settings.dmr_id = 0;
        REQUIRE(row("Own ID") == "No DMR ID");
        REQUIRE(row("PC") == "10.184.255.2");
    }
    SECTION("Own addresses")
    {
        World w(false, NET_AIR_USB_PC);
        state.settings.netAddress = NET_ADDRESS_OWN;
        strcpy(state.settings.netIp, "44.1.2.3/24");
        REQUIRE(row("Radio") == "44.1.2.254");
        REQUIRE(row("PC") == "44.1.2.3");
        REQUIRE(row("Own") == "44.1.2.3");
        REQUIRE(row("10.") == "10.184.55.253");
    }
    SECTION("Who answers where")
    {
        struct {
            bool usb;
            uint8_t choice;
            const char *own;
            const char *page;
            const char *ping;
            const char *second;
        } cases[] = {
            { false, NET_AIR_USB_PC, "Radio", "Air", "Radio", "-" },
            { false, NET_AIR_USB_SERVICES, "Radio", "Air", "Radio", "-" },
            { false, NET_AIR_USB_SECOND, "Nobody", "Air", "Radio",
              "12.35.56.3" },
            { true, NET_AIR_USB_PC, "PC", "Cable", "PC", "-" },
            { true, NET_AIR_USB_SERVICES, "Both", "Both", "PC", "-" },
            { true, NET_AIR_USB_SECOND, "PC", "Both", "Both", "12.35.56.3" },
        };
        for (const auto &c : cases) {
            World w(c.usb, c.choice);
            INFO("USB " << c.usb << ", choice " << (int)c.choice);
            REQUIRE(row("Answers") == c.own);
            REQUIRE(row("Web page 80") == c.page);
            REQUIRE(row("Tests 7-123") == c.page);
            REQUIRE(row("Ping") == c.ping);
            REQUIRE(row("2nd ID") == c.second);
            REQUIRE(row("Command 23") == "Off");
        }
    }
    SECTION("Turned on, but on no network")
    {
        World w(false, NET_AIR_USB_PC);
        state.channel.mode = OPMODE_FM;
        w.run(100);
        REQUIRE(row("Web page 80") == "Waits");
        REQUIRE(row("Answers") == "Nobody");
    }
    SECTION("Over the host link")
    {
        World w(false, NET_AIR_USB_PC);
        uint8_t resp[HOSTLINK_NET_BLOCK];
        uint8_t arg[] = { HOSTLINK_NET_ADDRESSES, 1 };
        size_t len = 0;
        REQUIRE(hostlink_netCommand(arg, 2, 0, resp, &len) == 0);
        REQUIRE(std::string(resp, resp + len)
                == std::string("Radio\0"
                               "10.184.255.1",
                               18));
        arg[1] = 200;
        REQUIRE(hostlink_netCommand(arg, 2, 0, resp, &len) == -ENOENT);
        REQUIRE(hostlink_netCommand(arg, 1, 0, resp, &len) == -EINVAL);
    }
}

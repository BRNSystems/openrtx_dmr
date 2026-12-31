/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "core/cps.h"
#include "core/inet.h"
#include "core/net_hostlink.h"
#include "core/netcard.h"
#include "core/settings.h"
#include "core/sha256.h"
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "protocols/data/dmr_icmp.h"

#include "air_channel.hpp"

static constexpr uint32_t OWN = 2308093;
static constexpr uint32_t OTHER = 2308094;
static const std::string HOST = "12.35.55.253";

using Bytes = std::vector<uint8_t>;

static AirChannel *channel = nullptr;

extern "C" bool __wrap_rtx_channelQuiet()
{
    return !channel->busy();
}

static unsigned readsInARow = 0; ///< Contacts since state_mutex was taken.
static unsigned mostReads = 0;

extern "C" int __real_pthread_mutex_lock(pthread_mutex_t *mutex);
extern "C" int __wrap_pthread_mutex_lock(pthread_mutex_t *mutex)
{
    if (mutex == &state_mutex)
        readsInARow = 0;
    return __real_pthread_mutex_lock(mutex);
}

extern "C" int __real_cps_readContact(contact_t *contact, uint16_t pos);
extern "C" int __wrap_cps_readContact(contact_t *contact, uint16_t pos)
{
    readsInARow++;
    if (readsInARow > mostReads)
        mostReads = readsInARow;
    return __real_cps_readContact(contact, pos);
}

static void put(Bytes &to, const uint32_t value, int bytes)
{
    while (bytes-- > 0)
        to.push_back(value >> (8 * bytes));
}

static uint32_t get(const uint8_t *p, const int bytes)
{
    uint32_t value = 0;
    for (int i = 0; i < bytes; i++)
        value = (value << 8) | p[i];
    return value;
}

static uint16_t transportSum(const uint32_t from, const uint32_t to,
                             const uint8_t protocol, const Bytes &data)
{
    Bytes pseudo;
    put(pseudo, NETCARD_IP(from), 4);
    put(pseudo, NETCARD_IP(to), 4);
    put(pseudo, protocol, 2);
    put(pseudo, data.size(), 2);
    return inet_fold(inet_sum(inet_sum(0, pseudo.data(), pseudo.size()),
                              data.data(), data.size()));
}

static struct dmrDataPacket ipPacket(const uint32_t from, const uint32_t to,
                                     const uint8_t protocol, const Bytes &data)
{
    struct dmrDataPacket pkt = {};
    Bytes ip;

    put(ip, 0x4500, 2);
    put(ip, 20 + data.size(), 2);
    put(ip, 0, 4);
    put(ip, 0x4000 | protocol, 2);
    put(ip, 0, 2);
    put(ip, NETCARD_IP(from), 4);
    put(ip, NETCARD_IP(to), 4);
    const uint16_t sum = inet_checksum(ip.data(), ip.size());
    ip[10] = sum >> 8;
    ip[11] = sum & 0xFF;
    ip.insert(ip.end(), data.begin(), data.end());
    pkt.src = from;
    pkt.dst = to;
    pkt.len = ip.size();
    pkt.sap = DMR_SAP_IP;
    pkt.format = DMR_DATA_UNCONFIRMED;
    memcpy(pkt.data, ip.data(), ip.size());
    return pkt;
}

static struct dmrDataPacket udpPacket(const uint16_t port,
                                      const std::string &text)
{
    Bytes udp;
    put(udp, 5000, 2);
    put(udp, port, 2);
    put(udp, 8 + text.size(), 2);
    put(udp, 0, 2);
    udp.insert(udp.end(), text.begin(), text.end());
    const uint16_t sum = transportSum(OTHER, OWN, 17, udp);
    udp[6] = sum >> 8;
    udp[7] = sum & 0xFF;
    return ipPacket(OTHER, OWN, 17, udp);
}

/*
 * A codeplug for the contacts, never the emulator's own state.
 */
static void openCodeplug()
{
    static bool opened = false;
    char dir[] = "/tmp/net_air_XXXXXX";

    if (opened)
        return;
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    const std::string cps = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create(const_cast<char *>(cps.c_str())) == 0);
    REQUIRE(cps_open(const_cast<char *>(cps.c_str())) == 0);
    opened = true;
}

/// The radio with its services, on a quiet channel.
struct Radio {
    AirChannel air;
    std::vector<struct dmrDataPacket> got; ///< What the other station hears.

    Radio()
    {
        openCodeplug();
        channel = &air;
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.dmr_id = OWN;
        state.settings.netServices = NET_SERVICES_TEST;
        state.settings.netAir = 1;
        state.settings.netAirShare = SCRIPT_TX_50_PERCENT;
        state.settings.netAirTime = SCRIPT_TX_10S;
        state.channel.mode = OPMODE_DMR;
        state.channel.rx_only = false;
        state.txDisable = false;
        state.time = { 12, 34, 56, 4, 31, 12, 26 };
        AirChannel::freq = 433450000;
        AirChannel::jammed = false;
        AirChannel::transmitting = false;
        // The share of time of the test before is used up no more
        AirChannel::now += 600000;
        air.heard = [this](const struct dmrDataPacket &pkt) {
            got.push_back(pkt);
        };
        run(100);
    }
    ~Radio()
    {
        state.settings.netAir = 0;
        run(100);
        channel = nullptr;
    }

    void run(const uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += AirChannel::STEP_MS)
            air.step();
    }

    /// Send a packet and wait for what comes back.
    size_t ask(const struct dmrDataPacket &pkt, const uint32_t ms = 15000)
    {
        got.clear();
        REQUIRE(air.send(pkt));
        run(ms);
        return got.size();
    }
};

/// A PC behind another radio: a TCP client with the habits of Linux.
class Peer
{
public:
    Peer(Radio &radio, const std::string &request)
        : radio(radio), request(request), srcPort(nextPort++)
    {
        radio.air.heard = [this](const struct dmrDataPacket &p) { hear(p); };
        start = AirChannel::now;
        queue(SYN, 0, "");
        timer = AirChannel::now + rto;
    }

    ~Peer()
    {
        radio.air.heard = [](const struct dmrDataPacket &) {};
    }

    /// Run until the radio has closed, or for a time.
    bool run(const uint32_t ms)
    {
        const uint32_t end = AirChannel::now + ms;
        while (!closed && ((int32_t)(AirChannel::now - end) < 0))
            step();
        took = AirChannel::now - start;
        // The last acknowledgement
        for (int i = 0; i < 1000; i++)
            step();
        return closed;
    }

    void step()
    {
        radio.air.step();
        quietFor = radio.air.busy() ? 0 : (quietFor + AirChannel::STEP_MS);
        // The same rules as in netbridge.c: two looks, 200 ms apart
        if (!waiting.empty() && (quietFor >= 400)) {
            if (radio.air.send(waiting.front())) {
                waiting.pop_front();
                sent++;
            }
        }
        if (((int32_t)(AirChannel::now - timer) >= 0) && (acked < end())
            && !reset) {
            rto = (rto < 60000) ? (rto * 2) : 120000;
            timer = AirChannel::now + rto;
            repeat();
        }
    }

    std::string received;
    bool closed = false;
    bool reset = false;
    uint32_t took = 0;
    uint32_t sent = 0;

private:
    enum Flag : uint8_t { FIN = 1, SYN = 2, RST = 4, ACK = 16 };

    /// After all there is to send: SYN, request and, once closed, FIN.
    uint32_t end() const
    {
        return 1 + (connected ? request.size() : 0) + (closed ? 1 : 0);
    }

    void repeat()
    {
        if (acked == 0) {
            queue(SYN, 0, "");
        } else if (acked <= request.size()) {
            for (size_t at = acked - 1; at < request.size(); at += 440)
                queue(ACK, 1 + at, request.substr(at, 440));
        } else {
            queue(ACK | FIN, acked, "");
        }
    }

    void queue(const uint8_t flags, const uint32_t seq, const std::string &data)
    {
        Bytes s;
        put(s, srcPort, 2);
        put(s, 80, 2);
        put(s, ISN + seq, 4);
        put(s, ack, 4);
        put(s, 0x5000 | flags, 2);
        put(s, 60000, 2);
        put(s, 0, 4);
        s.insert(s.end(), data.begin(), data.end());
        const uint16_t sum = transportSum(OTHER, OWN, 6, s);
        s[16] = sum >> 8;
        s[17] = sum & 0xFF;
        if (waiting.size() < 6)
            waiting.push_back(ipPacket(OTHER, OWN, 6, s));
    }

    void hear(const struct dmrDataPacket &pkt)
    {
        const uint8_t *seg = pkt.data + 20;
        const size_t len = pkt.len - 20;

        if ((pkt.data[9] != 6) || (get(seg + 2, 2) != srcPort))
            return;
        REQUIRE(transportSum(OWN, OTHER, 6, Bytes(seg, seg + len)) == 0);
        const uint8_t flags = seg[13];
        const size_t header = (seg[12] >> 4) * 4;
        if ((flags & RST) != 0) {
            reset = true;
            return;
        }

        const uint32_t nowAcked = get(seg + 8, 4) - ISN;
        if ((nowAcked > acked) && (nowAcked <= end())) {
            acked = nowAcked;
            rto = 3000;
            timer = AirChannel::now + rto;
        }
        if ((flags & SYN) != 0) {
            ack = get(seg + 4, 4) + 1;
            if (!connected) {
                connected = true;
                queue(ACK, 1, "");
                repeat();
            }
            return;
        }
        if ((get(seg + 4, 4) == ack) && ((len > header) || (flags & FIN))) {
            received.append((const char *)seg + header, len - header);
            ack += len - header;
            if ((flags & FIN) != 0) {
                ack++;
                closed = true;
                timer = AirChannel::now + rto;
                queue(ACK | FIN, 1 + request.size(), "");
                return;
            }
        }
        if ((len > header) || ((flags & FIN) != 0))
            queue(ACK, acked, "");
    }

    static constexpr uint32_t ISN = 0x10000;
    static uint16_t nextPort;
    Radio &radio;
    std::string request;
    std::deque<struct dmrDataPacket> waiting;
    uint16_t srcPort;
    uint32_t ack = 0;
    uint32_t acked = 0;
    uint32_t rto = 1000;
    uint32_t timer = 0;
    uint32_t quietFor = 0;
    uint32_t start = 0;
    bool connected = false;
};

uint16_t Peer::nextPort = 41000;

static std::string getPage(const std::string &path)
{
    return "GET " + path + " HTTP/1.1\r\nHost: " + HOST + "\r\n\r\n";
}

TEST_CASE("The page of the radio by radio", "[net_air]")
{
    Radio radio;
    Peer peer(radio, getPage("/"));

    REQUIRE(peer.run(120000));
    INFO(peer.received);
    REQUIRE(peer.received.find("HTTP/1.1 200 OK") == 0);
    REQUIRE(peer.received.find("<p>dmr ") != std::string::npos);
    REQUIRE(radio.air.replies);
    // Some 14 s: SYN, request and page, at 200 bytes a second
    REQUIRE(peer.took < 20000);
    REQUIRE(radio.air.sent <= 6);
    // Nothing more once it is over
    const uint32_t before = radio.air.sent;
    radio.run(600000);
    REQUIRE(radio.air.sent == before);
}

TEST_CASE("Pages get through a channel that loses packets", "[net_air]")
{
    for (const uint32_t loss : { 10, 25 }) {
        Radio radio;
        radio.air.loss = loss;
        Peer peer(radio, getPage("/radio/"));
        REQUIRE(peer.run(900000));
        INFO(peer.received);
        REQUIRE(peer.received.find("HTTP/1.1 200 OK") == 0);
        REQUIRE(peer.received.find("<p>dmr ") != std::string::npos);
    }
}

TEST_CASE("UDP services by radio", "[net_air]")
{
    Radio radio;

    SECTION("Echo")
    {
        REQUIRE(radio.ask(udpPacket(7, "hello")) == 1);
        const struct dmrDataPacket &pkt = radio.got[0];
        REQUIRE(pkt.src == OWN);
        REQUIRE(pkt.dst == OTHER);
        REQUIRE(pkt.reply);
        REQUIRE(inet_checksum(pkt.data, 20) == 0);
        const Bytes udp(pkt.data + 20, pkt.data + pkt.len);
        REQUIRE(transportSum(OWN, OTHER, 17, udp) == 0);
        REQUIRE(std::string(udp.begin() + 8, udp.end()) == "hello");
        REQUIRE(get(&udp[2], 2) == 5000);
    }
    SECTION("The time")
    {
        REQUIRE(radio.ask(udpPacket(13, "")) == 1);
        const struct dmrDataPacket &pkt = radio.got[0];
        REQUIRE(std::string(pkt.data + 28, pkt.data + pkt.len)
                == "2026-12-31 12:34:56 UTC\r\n");
    }
    SECTION("Not chargen, and refused only with the setting")
    {
        REQUIRE(radio.ask(udpPacket(19, "")) == 0);
        REQUIRE(radio.ask(udpPacket(4007, "x")) == 0);
        state.settings.netAirErrors = 1;
        REQUIRE(radio.ask(udpPacket(19, "")) == 1);
        REQUIRE(radio.got[0].data[9] == 1);
        REQUIRE(radio.got[0].data[20] == 3);
        REQUIRE(radio.got[0].data[21] == 3);
    }
}

TEST_CASE("Nothing answers what is not for the radio alone", "[net_air]")
{
    Radio radio;
    state.settings.netAirErrors = 1;
    const struct dmrDataPacket good = udpPacket(7, "hello");
    struct dmrDataPacket pkt = good;

    SECTION("A talkgroup")
    {
        pkt.group = true;
        REQUIRE(radio.ask(pkt) == 0);
    }
    SECTION("Another ID, all call and itself")
    {
        for (const uint32_t dst : { OTHER + 1, 0xFFFFFFU }) {
            pkt = good;
            pkt.dst = dst;
            REQUIRE(radio.ask(pkt) == 0);
        }
        pkt = good;
        pkt.src = OWN;
        REQUIRE(radio.ask(pkt) == 0);
    }
    SECTION("Addresses that are not those of the stations")
    {
        pkt = ipPacket(OTHER + 1, OWN, 17, { 0x13, 0x88, 0, 7, 0, 8, 0, 0 });
        pkt.src = OTHER;
        REQUIRE(radio.ask(pkt) == 0);
        pkt = ipPacket(OTHER, OWN + 1, 17, { 0x13, 0x88, 0, 7, 0, 8, 0, 0 });
        pkt.dst = OWN;
        REQUIRE(radio.ask(pkt) == 0);
    }
    SECTION("Changed or cut short")
    {
        for (size_t i = 0; i < good.len; i++) {
            pkt = good;
            pkt.data[i] ^= 0x10;
            REQUIRE(radio.ask(pkt, 3000) == 0);
            pkt = good;
            pkt.len = i;
            REQUIRE(radio.ask(pkt, 3000) == 0);
        }
    }
    SECTION("An error of ICMP")
    {
        Bytes icmp = { 3, 3, 0, 0, 0, 0, 0, 0 };
        icmp.insert(icmp.end(), good.data, good.data + 28);
        const uint16_t sum = inet_checksum(icmp.data(), icmp.size());
        icmp[2] = sum >> 8;
        icmp[3] = sum & 0xFF;
        REQUIRE(radio.ask(ipPacket(OTHER, OWN, 1, icmp)) == 0);
    }
    REQUIRE(radio.air.sent == 0);
}

TEST_CASE("The settings and inhibits keep the radio silent", "[net_air]")
{
    Radio radio;
    const struct dmrDataPacket pkt = udpPacket(7, "hello");

    SECTION("Off")
    {
        state.settings.netAir = 0;
    }
    SECTION("Services off")
    {
        state.settings.netServices = NET_SERVICES_OFF;
    }
    SECTION("FM")
    {
        state.channel.mode = OPMODE_FM;
    }
    SECTION("No ID")
    {
        state.settings.dmr_id = 0;
    }
    SECTION("A channel to receive only")
    {
        state.channel.rx_only = true;
    }
    SECTION("TX disabled")
    {
        state.txDisable = true;
    }
    SECTION("TX disabled for the rtx thread")
    {
        radio.air.txDisable = true;
    }
    radio.run(100);
    REQUIRE(radio.ask(pkt) == 0);
    REQUIRE(radio.air.sent == 0);
}

TEST_CASE("Contacts only", "[net_air]")
{
    Radio radio;
    contact_t contact = {};

    state.settings.netAirKnown = 1;
    REQUIRE(radio.ask(udpPacket(7, "hello")) == 0);

    strcpy(contact.name, "Peter");
    contact.mode = OPMODE_DMR;
    contact.info.dmr.id = OTHER;
    REQUIRE(cps_insertContact(contact, 0) == 0);
    // Looked up again after a minute
    radio.run(60000);
    REQUIRE(radio.ask(udpPacket(7, "hello")) == 1);

    // The screen waits for one contact at most, not for a long list
    contact.info.dmr.id = OTHER + 1;
    for (int i = 0; i < 20; i++)
        REQUIRE(cps_insertContact(contact, 0) == 0);
    radio.run(60000);
    mostReads = 0;
    REQUIRE(radio.ask(udpPacket(7, "hello")) == 1);
    REQUIRE(mostReads == 1);
}

TEST_CASE("A busy channel is waited for, not for ever", "[net_air]")
{
    Radio radio;
    REQUIRE(radio.air.send(udpPacket(7, "hello")));
    radio.run(AirChannel::airtime(33) - 50);
    AirChannel::jammed = true;

    SECTION("Quiet soon")
    {
        radio.run(4000);
        REQUIRE(radio.air.sent == 0);
        AirChannel::jammed = false;
        radio.run(3000);
        REQUIRE(radio.got.size() == 1);
    }
    SECTION("Quiet too late")
    {
        radio.run(20000);
        AirChannel::jammed = false;
        radio.run(20000);
        REQUIRE(radio.air.sent == 0);
    }
}

TEST_CASE("The share of time is kept", "[net_air]")
{
    Radio radio;
    state.settings.netAirShare = SCRIPT_TX_5_PERCENT;
    const uint32_t start = AirChannel::now;
    size_t answers = 0;

    for (int i = 0; i < 400; i++)
        answers += radio.ask(udpPacket(7, std::string(400, 'x')), 6000);
    const uint32_t lasted = AirChannel::now - start;
    REQUIRE(answers > 0);
    // 5 % of the time, 5 % of 5 min at once, and the last one whole
    REQUIRE(radio.air.sentMs <= ((lasted / 20) + 15000 + 3000));
    REQUIRE(radio.air.sentMs >= (lasted / 25));
    REQUIRE(radio.air.cut == 0);
}

TEST_CASE("Answers to pings count too", "[net_air]")
{
    Radio radio;
    struct dmrDataPacket ping;
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 1, 1 };
    size_t answers = 0;

    state.settings.netServices = NET_SERVICES_OFF;
    state.settings.netAir = 0;
    dmrIcmp_request(&ping, OTHER, OWN, &echo, 400);
    REQUIRE(radio.ask(ping) == 0);
    state.settings.dmrPingReply = 1;
    REQUIRE(radio.ask(ping) == 1);
    REQUIRE(radio.got[0].reply);

    state.settings.netAirShare = SCRIPT_TX_1_PERCENT;
    for (int i = 0; i < 20; i++)
        answers += radio.ask(ping, 6000);
    REQUIRE(answers <= 2);
}

TEST_CASE("A transmission that is too long is ended", "[net_air]")
{
    Radio radio;
    state.settings.netAirTime = SCRIPT_TX_5S;
    radio.air.extra = 60000;
    REQUIRE(radio.ask(udpPacket(7, "hello"), 30000) == 0);
    REQUIRE(radio.air.sent == 1);
    REQUIRE(radio.air.cut == 1);
}

TEST_CASE("Another mode or channel ends the connections", "[net_air]")
{
    Radio radio;
    Peer peer(radio, getPage("/"));
    for (int i = 0; i < 500; i++)
        peer.step();
    REQUIRE(radio.air.sent > 0);

    SECTION("A mode without packets")
    {
        state.channel.mode = OPMODE_FM;
        radio.run(100);
        const uint32_t before = radio.air.sent;
        REQUIRE_FALSE(peer.run(60000));
        REQUIRE(radio.air.sent <= (before + 1));
    }
    SECTION("From DMR to M17")
    {
        state.channel.mode = OPMODE_M17;
        radio.run(5000);
        REQUIRE_FALSE(peer.run(60000));
        // A new one works
        Peer fresh(radio, getPage("/"));
        REQUIRE(fresh.run(120000));
        REQUIRE(fresh.received.find("<p>m17 ") != std::string::npos);
    }
    SECTION("Another frequency: no answer there to a station from here")
    {
        AirChannel::freq = 433500000;
        const uint32_t before = radio.air.sent;
        radio.run(300000);
        REQUIRE(radio.air.sent == before);
    }
    SECTION("TX disabled in between, then the page goes on")
    {
        state.txDisable = true;
        const uint32_t before = radio.air.sent;
        for (int i = 0; i < 1500; i++)
            peer.step();
        REQUIRE(radio.air.sent == before);
        state.txDisable = false;
        REQUIRE(peer.run(300000));
        REQUIRE(peer.received.find("HTTP/1.1 200 OK") == 0);
    }
}

static std::string hash(const std::string &text)
{
    struct sha256 ctx;
    uint8_t digest[SHA256_BYTES];
    std::string out;
    char digits[3];

    sha256_init(&ctx);
    sha256_update(&ctx, text.data(), text.size());
    sha256_final(&ctx, digest);
    for (const uint8_t byte : digest) {
        snprintf(digits, sizeof(digits), "%02x", byte);
        out += digits;
    }
    return out;
}

static std::string between(const std::string &text, const std::string &from,
                           const std::string &to)
{
    const size_t at = text.find(from);
    if (at == std::string::npos)
        return "";
    const size_t start = at + from.size();
    return text.substr(start, text.find(to, start) - start);
}

/// A request with the password: first the 401 with the nonce, as browsers do.
static std::string askWithPassword(Radio &radio, const std::string &method,
                                   const std::string &uri,
                                   const std::string &form = "")
{
    const std::string head = method + " " + uri + " HTTP/1.1\r\nHost: " + HOST
                           + "\r\nContent-Length: "
                           + std::to_string(form.size()) + "\r\n";
    Peer first(radio, head + "\r\n" + form);
    REQUIRE(first.run(200000));
    REQUIRE(first.received.find("HTTP/1.1 401") == 0);

    const std::string nonce = between(first.received, "nonce=\"", "\"");
    const std::string answer =
        hash(hash("me:OpenRTX:secret word") + ":" + nonce + ":00000001:ab:auth:"
             + hash(method + ":" + uri));
    Peer second(radio, head
                           + "Authorization: Digest username=\"me\", "
                             "realm=\"OpenRTX\", nonce=\""
                           + nonce + "\", uri=\"" + uri
                           + "\", response=\"" + answer
                           + "\", algorithm=SHA-256, qop=auth, nc=00000001, "
                             "cnonce=\"ab\"\r\n\r\n"
                           + form);
    const bool done = second.run(200000);
    INFO(second.received.size() << second.received << radio.air.sent);
    REQUIRE(done);
    return second.received;
}

TEST_CASE("Changes by radio need a setting of their own", "[net_air]")
{
    Radio radio;
    strcpy(state.settings.netPassword, "secret word");
    state.settings.netPages = (1U << NET_PAGE_CONFIG);
    state.settings.netChange = 1;

    SECTION("Off")
    {
        REQUIRE(askWithPassword(radio, "POST", "/radio/config", "t=1")
                    .find("HTTP/1.1 403")
                == 0);
    }
    SECTION("On")
    {
        state.settings.netAirChange = 1;
        const std::string page = askWithPassword(radio, "GET", "/radio/config");
        const std::string token = between(page, "name=\"t\" value=\"", "\"");
        INFO(page);
        REQUIRE(token.size() == 16);
        const std::string answer = askWithPassword(
            radio, "POST", "/radio/config", "t=" + token + "&c=squelch&v=3");
        INFO(answer);
        REQUIRE(answer.find("HTTP/1.1 403") != 0);
        REQUIRE(answer.find("HTTP/1.1 401") != 0);
    }
}

/// Send a datagram to the host link, and return the payload that comes back.
static std::string hostlink(Radio &radio, const std::string &data)
{
    if (radio.ask(udpPacket(NETCARD_HOSTLINK_PORT, data)) == 0)
        return "";
    const struct dmrDataPacket &pkt = radio.got[0];
    REQUIRE(pkt.data[9] == 17);
    return std::string(pkt.data + 28, pkt.data + pkt.len);
}

static std::string mac(const std::string &key, const std::string &data,
                       const size_t len)
{
    uint8_t out[SHA256_BYTES];
    struct hmacSha256 ctx;

    hmacSha256_init(&ctx, key.data(), key.size());
    hmacSha256_update(&ctx, data.data(), data.size());
    hmacSha256_final(&ctx, out);
    return std::string((const char *)out, len);
}

TEST_CASE("Host link by radio", "[net_air]")
{
    using namespace std::string_literals;
    Radio radio;
    const std::string nonce(16, 'n');
    const std::string hello = "RL\x01"s + nonce;

    SECTION("Off, or without a password, it is silent")
    {
        REQUIRE(hostlink(radio, hello).empty());
        state.settings.netAirHostlink = 1;
        REQUIRE(hostlink(radio, hello).empty());
        strcpy(state.settings.netPassword, "secret word");
        state.settings.netAirHostlink = 0;
        REQUIRE(hostlink(radio, hello).empty());
    }
    SECTION("A session")
    {
        strcpy(state.settings.netPassword, "secret word");
        state.settings.netAirHostlink = 1;
        radio.run(100);
        // A bare ping, which the cable answers
        REQUIRE(hostlink(radio, "\xC0\x01\x01\x00\x00\xC0"s).empty());
        // Not logged in
        const std::string junk(20, 'x');
        REQUIRE(hostlink(radio, "RL\x05"s + junk).substr(0, 3) == "RL\x06"s);

        const std::string challenge = hostlink(radio, hello);
        REQUIRE(challenge.size() == 36);
        const std::string key = mac(
            "secret word", "OpenRTX host link" + challenge.substr(4), 32);
        const std::string welcome =
            hostlink(radio, "RL\x03"s + challenge.substr(4)
                                + mac(key, "login", 16));
        REQUIRE(welcome.substr(20) == mac(key, "welcome", 16));

        const std::string counter = "\x01\0\0\0"s;
        const std::string body = "\xC0question\xC0";
        const std::string data = "RL\x05"s + counter
                               + mac(key, "\0"s + counter + body, 12) + body;
        REQUIRE(hostlink(radio, data).empty());
        uint8_t buf[64];
        REQUIRE(netHostlink_read(buf, sizeof(buf)) == (ssize_t)body.size());

        // A long frame goes in pieces, in order
        const std::string frame(1000, 'f');
        radio.got.clear();
        REQUIRE(netHostlink_write(frame.data(), frame.size()) == 1000);
        REQUIRE(netHostlink_write(frame.data(), frame.size()) == -1);
        radio.run(20000);
        REQUIRE(radio.got.size() == 3);
        std::string back;
        for (const struct dmrDataPacket &pkt : radio.got) {
            const std::string d(pkt.data + 28, pkt.data + pkt.len);
            REQUIRE(d.substr(7, 12)
                    == mac(key, "\x01"s + d.substr(3, 4) + d.substr(19), 12));
            back += d.substr(19);
        }
        REQUIRE(back == frame);

        // The same datagram again is an old one
        hostlink(radio, data);
        REQUIRE(netHostlink_read(buf, sizeof(buf)) == 0);
        // Another mode ends it
        state.channel.mode = OPMODE_FM;
        radio.run(100);
        REQUIRE_FALSE(netHostlink_active(true));
    }
}

TEST_CASE("Page by radio under the address the other PC has for it",
          "[net_air]")
{
    Radio radio;

    strcpy(state.settings.netIp, "44.1.2.3/24");
    const std::string low = std::to_string((OWN >> 8) & 0xFF) + "."
                          + std::to_string(OWN & 0xFF);
    for (const std::string &host :
         { "10.184." + low, std::string("44.1.2.3"), std::string("44.1.2.4"),
           std::string("radio.example") }) {
        INFO(host);
        Peer peer(radio, "GET /radio/status.json HTTP/1.1\r\nHost: " + host
                             + "\r\n\r\n");
        REQUIRE(peer.run(120000));
        const bool own = (host != "44.1.2.4") && (host != "radio.example");
        REQUIRE((peer.received.find(" 200 ") != std::string::npos) == own);
    }
}

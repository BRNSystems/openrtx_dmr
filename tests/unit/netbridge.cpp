/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/hostlink.h"
#include "core/net_air.h"
#include "core/net_auth.h"
#include "core/net_services.h"
#include "core/net_socket.h"
#include "core/inet.h"
#include "core/net_address.h"
#include "core/net_hostlink.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"

static constexpr uint32_t OWN_ID = 2308092;
static constexpr uint32_t PEER_ID = 2308093;
static constexpr uint32_t RADIO = 0xFFFF01;
static constexpr uint8_t MAC[6] = { 2, 0, 0, 0, 0, 1 };

state_t state;
static rssi_t level;
static bool dmrMode;
static int sleeps;

rssi_t rtx_getRssi()
{
    return level;
}
bool rtx_rxSquelchOpen()
{
    return false;
}
bool rtx_carriesIp(const uint8_t)
{
    return dmrMode;
}
void sleepFor(unsigned int, unsigned int)
{
    sleeps++;
}


// The services, seen from here: port 7 echoes, the rest is closed
static std::vector<uint8_t> segment; ///< The next one to send.

void netServices_readHosts(void)
{
}
uint32_t netServices_random(void)
{
    return 4;
}
int netServices_udp(const uint8_t, const uint16_t, const uint16_t port, const uint8_t *data,
                    const size_t len, uint8_t *out)
{
    memcpy(out, data, len);
    return (port == 7) ? (int)len : -ECONNREFUSED;
}
size_t netServices_tcp(const uint8_t, const uint32_t, const uint8_t *,
                       const size_t, const uint32_t, uint8_t *)
{
    return 0;
}
size_t netServices_poll(const uint8_t, const uint32_t, uint8_t *out,
                        uint32_t *dstIp)
{
    const size_t len = segment.size();
    memcpy(out, segment.data(), len);
    *dstIp = 0x0C000000 | OWN_ID;
    segment.clear();
    return len;
}
static uint32_t secondId; ///< Of the radio, core/net_air.h.
bool netAir_isSecond(const uint32_t id)
{
    return (secondId != 0) && (id == secondId);
}
// No connection of the radio's own
bool netSocket_udp(const uint32_t, const uint16_t, const uint16_t,
                   const uint8_t *, const size_t)
{
    return false;
}
bool netSocket_tcp(const uint32_t, const uint8_t *, const size_t,
                   const uint32_t)
{
    return false;
}
size_t netSocket_poll(const uint8_t, const uint32_t, uint8_t *,
                      struct netSocketPacket *)
{
    return 0;
}
void netSocket_linkDown(const uint8_t, const int)
{
}
size_t hostlink_refuse(const uint8_t *, const size_t, uint8_t *out)
{
    out[0] = 'X';
    return 1;
}

/// UDP packet in a frame of the PC, from radio address src to dst.
static std::vector<uint8_t> frame(const uint32_t src, const uint32_t dst,
                                  const uint16_t port, const size_t len,
                                  const uint8_t mark)
{
    std::vector<uint8_t> f(42 + len, mark);
    memset(f.data(), 0x00, 42);
    f[6] = 2;
    f[11] = 2;
    f[12] = 0x08;
    uint8_t *ip = f.data() + 14;
    ip[0] = 0x45;
    ip[2] = (28 + len) >> 8;
    ip[3] = 28 + len;
    ip[8] = 64;
    ip[9] = 17;
    ip[12] = ip[16] = 12;
    for (int i = 0; i < 3; i++) {
        ip[13 + i] = src >> (16 - 8 * i);
        ip[17 + i] = dst >> (16 - 8 * i);
    }
    uint32_t sum = 0;
    for (int i = 0; i < 20; i += 2)
        sum += (ip[i] << 8) | ip[i + 1];
    sum = (sum & 0xFFFF) + (sum >> 16);
    sum = ~((sum & 0xFFFF) + (sum >> 16));
    ip[10] = sum >> 8;
    ip[11] = sum;
    ip[20] = 0x13; // Source port 5000
    ip[21] = 0x88;
    ip[22] = port >> 8;
    ip[23] = port;
    ip[24] = (8 + len) >> 8;
    ip[25] = 8 + len;
    return f;
}

struct Bridge {
    uint8_t out[NETCARD_FRAME_MAX];
    struct dmrDataPacket pkt = {};
    long long now = 1000;

    Bridge()
    {
        memset(&state, 0x00, sizeof(state));
        state.settings.sqlDbm = -100;
        state.settings.usbNetTx = NETBRIDGE_TX_ON;
        state.settings.netAddress = NET_ADDRESS_ID;
        level = -120;
        dmrMode = true;
        REQUIRE(netbridge_start(OWN_ID, MAC) == 0);
    }

    ~Bridge()
    {
        netbridge_stop();
    }

    size_t send(const uint32_t dst, const uint16_t port, const size_t len,
                const uint8_t mark = 0)
    {
        const std::vector<uint8_t> f = frame(OWN_ID, dst, port, len, mark);
        return netbridge_fromPc(f.data(), f.size(), out);
    }

    /// Send a payload to the host link of the radio.
    size_t sendHostlink(const std::vector<uint8_t> &payload,
                        const uint32_t from = OWN_ID)
    {
        std::vector<uint8_t> f = frame(from, RADIO, NETCARD_HOSTLINK_PORT,
                                       payload.size(), 0);
        memcpy(f.data() + 42, payload.data(), payload.size());
        return netbridge_fromPc(f.data(), f.size(), out);
    }

    std::vector<uint8_t> key;
    uint32_t counter = 0;

    std::vector<uint8_t> mac(const std::vector<uint8_t> &with,
                             const std::vector<uint8_t> &data, const size_t len)
    {
        struct hmacSha256 ctx;
        std::vector<uint8_t> sum(SHA256_BYTES);
        hmacSha256_init(&ctx, with.data(), with.size());
        hmacSha256_update(&ctx, data.data(), data.size());
        hmacSha256_final(&ctx, sum.data());
        sum.resize(len);
        return sum;
    }

    /// Log in, as docs/specs/net-services.md says.
    void login(const std::string &password = "password")
    {
        strcpy(state.settings.netPassword, "password");
        std::vector<uint8_t> hello(19, 9);
        memcpy(hello.data(), "RL\x01", 3);
        REQUIRE(sendHostlink(hello) == (42 + 36));
        const std::vector<uint8_t> nonces(out + 46, out + 78);
        const std::string label = "OpenRTX host link";
        std::vector<uint8_t> seed(label.begin(), label.end());
        seed.insert(seed.end(), nonces.begin(), nonces.end());
        key = mac({ password.begin(), password.end() }, seed, 32);
        std::vector<uint8_t> login = { 'R', 'L', 3 };
        login.insert(login.end(), nonces.begin(), nonces.end());
        const std::vector<uint8_t> proof = mac(key, { 'l', 'o', 'g', 'i', 'n' },
                                               16);
        login.insert(login.end(), proof.begin(), proof.end());
        REQUIRE(sendHostlink(login) == (42 + 36));
        REQUIRE(out[45] == NET_AUTH_ACCEPTED);
        counter = 0;
    }

    /// A datagram of the session.
    size_t sendData(const size_t len, const uint8_t mark)
    {
        counter++;
        std::vector<uint8_t> text = { 0, (uint8_t)counter, 0, 0, 0 };
        text.insert(text.end(), len, mark);
        const std::vector<uint8_t> sum = mac(key, text, 12);
        std::vector<uint8_t> d = { 'R', 'L', 5, (uint8_t)counter, 0, 0, 0 };
        d.insert(d.end(), sum.begin(), sum.end());
        d.insert(d.end(), len, mark);
        return sendHostlink(d);
    }

    /// Poll for a time, up to the first frame for the PC.
    size_t poll(const long long ms)
    {
        for (long long end = now + ms; now < end; now += 5) {
            const size_t len = netbridge_poll(out, now);
            if (len != 0)
                return len;
        }
        return 0;
    }

    /// The frame in out is an ICMP unreachable of this code.
    bool refused(const uint8_t code) const
    {
        return (out[23] == 1) && (out[34] == 3) && (out[35] == code);
    }
};

TEST_CASE("Network bridge sends a packet once the channel is quiet",
          "[netbridge]")
{
    Bridge b;

    level = -60;
    REQUIRE(b.send(PEER_ID, 7, 100, 0x55) == 0);
    REQUIRE(b.poll(3000) == 0);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);

    // A single quiet look is not enough
    level = -120;
    b.poll(195);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
    b.poll(300);
    REQUIRE(netbridge_takeTx(&b.pkt));
    REQUIRE(b.pkt.dst == PEER_ID);
    REQUIRE(b.pkt.sap == DMR_SAP_IP);
    REQUIRE(b.pkt.group == false);
    REQUIRE(b.pkt.format == DMR_DATA_UNCONFIRMED);
    REQUIRE(b.pkt.rate == DMR_DATA_RATE12);
    REQUIRE(b.pkt.len == 128);
    REQUIRE(b.pkt.data[127] == 0x55);

    // Once only, and no news is good news
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
    netbridge_txDone(0);
    REQUIRE(b.poll(1000) == 0);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

TEST_CASE("Network bridge sends at once on a channel quiet for long",
          "[netbridge]")
{
    Bridge b;

    REQUIRE(b.poll(1000) == 0);
    REQUIRE(b.send(PEER_ID, 7, 10) == 0);

    SECTION("still quiet")
    {
        b.poll(5);
        REQUIRE(netbridge_takeTx(&b.pkt));
    }
    SECTION("someone has just started")
    {
        level = -60;
        b.poll(5);
        REQUIRE(netbridge_takeTx(&b.pkt) == false);

        // All the looks again
        level = -120;
        b.poll(195);
        REQUIRE(netbridge_takeTx(&b.pkt) == false);
        b.poll(400);
        REQUIRE(netbridge_takeTx(&b.pkt));
    }
}

TEST_CASE("Network bridge sends packets one after the other", "[netbridge]")
{
    Bridge b;
    state.settings.usbNetTx = NETBRIDGE_TX_CONFIRMED;

    // Six wait, more are dropped
    for (uint8_t i = 1; i <= 8; i++)
        REQUIRE(b.send(PEER_ID, 7, 10, i) == 0);

    for (uint8_t i = 1; i <= 6; i++) {
        REQUIRE(b.poll(1000) == 0);
        REQUIRE(netbridge_takeTx(&b.pkt));
        REQUIRE(b.pkt.format == DMR_DATA_CONFIRMED);
        REQUIRE(b.pkt.rate == DMR_DATA_RATE34);
        REQUIRE(b.pkt.data[30] == i);
        REQUIRE(b.poll(1000) == 0);
        REQUIRE(netbridge_takeTx(&b.pkt) == false);
        netbridge_txDone(0);
    }
    b.poll(1000);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

TEST_CASE("Network bridge never sends without permission", "[netbridge]")
{
    Bridge b;

    SECTION("setting off")
    {
        state.settings.usbNetTx = NETBRIDGE_TX_OFF;
        REQUIRE(b.send(PEER_ID, 7, 10) != 0);
        REQUIRE(b.refused(NETCARD_PROHIBITED));
    }
    SECTION("no DMR channel")
    {
        dmrMode = false;
        REQUIRE(b.send(PEER_ID, 7, 10) != 0);
        REQUIRE(b.refused(NETCARD_PROHIBITED));
    }
    SECTION("switched off while it waits")
    {
        level = -60;
        REQUIRE(b.send(PEER_ID, 7, 10) == 0);
        REQUIRE(b.poll(1000) == 0);
        state.settings.usbNetTx = NETBRIDGE_TX_OFF;
        level = -120;
        REQUIRE(b.poll(100) != 0);
        REQUIRE(b.refused(NETCARD_PROHIBITED));
    }

    b.poll(20000);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

TEST_CASE("Network bridge tells the PC of failures", "[netbridge]")
{
    Bridge b;

    SECTION("the channel stays busy")
    {
        level = -60;
        REQUIRE(b.send(PEER_ID, 7, 10) == 0);
        REQUIRE(b.poll(9900) == 0);
        REQUIRE(b.poll(200) != 0);
        REQUIRE(b.refused(NETCARD_HOST_UNREACHABLE));
    }
    SECTION("no answer")
    {
        b.send(PEER_ID, 7, 10);
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&b.pkt));
        netbridge_txDone(-ETIMEDOUT);
        REQUIRE(b.poll(10) != 0);
        REQUIRE(b.refused(NETCARD_HOST_UNREACHABLE));
    }
    SECTION("TX disabled in the radio")
    {
        b.send(PEER_ID, 7, 10);
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&b.pkt));
        netbridge_txDone(-EPERM);
        REQUIRE(b.poll(10) != 0);
        REQUIRE(b.refused(NETCARD_PROHIBITED));
    }

    // The next one goes its way
    level = -120;
    b.send(PEER_ID, 7, 10);
    b.poll(1000);
    REQUIRE(netbridge_takeTx(&b.pkt));
}

TEST_CASE("Network bridge never sends to the radio's own second ID",
          "[netbridge]")
{
    Bridge b;

    secondId = PEER_ID;
    b.send(PEER_ID, 7, 10);
    REQUIRE(b.refused(NETCARD_HOST_UNREACHABLE));
    b.poll(1000);
    REQUIRE_FALSE(netbridge_takeTx(&b.pkt));
    secondId = 0;
}

TEST_CASE("Network bridge hands received packets to the PC", "[netbridge]")
{
    Bridge b;
    const std::vector<uint8_t> f = frame(PEER_ID, OWN_ID, 7, 50, 0x77);
    struct dmrDataPacket pkt = {};
    pkt.src = PEER_ID;
    pkt.dst = OWN_ID;
    pkt.sap = DMR_SAP_IP;
    pkt.len = f.size() - 14;
    memcpy(pkt.data, f.data() + 14, pkt.len);

    netbridge_rx(&pkt, OWN_ID);
    REQUIRE(b.poll(10) == f.size());
    REQUIRE(memcmp(b.out + 14, pkt.data, pkt.len) == 0);
    REQUIRE(b.poll(10) == 0);

    // For another radio, another service
    netbridge_rx(&pkt, PEER_ID);
    pkt.sap = 10;
    netbridge_rx(&pkt, OWN_ID);
    REQUIRE(b.poll(10) == 0);

    // One to the radio's own address from the air never reaches the host link
    const std::vector<uint8_t> h = frame(PEER_ID, RADIO, NETCARD_HOSTLINK_PORT,
                                         50, 0x77);
    pkt.sap = DMR_SAP_IP;
    memcpy(pkt.data, h.data() + 14, pkt.len);
    netbridge_rx(&pkt, OWN_ID);
    b.poll(10);
    uint8_t buf[64];
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 0);
}

TEST_CASE("Network bridge keeps the host link behind the password",
          "[netbridge]")
{
    Bridge b;
    uint8_t buf[64];
    const uint8_t reply[] = { 0xC0, 1, 0xC0 };

    // A bare frame is refused, and does not get further
    REQUIRE(b.sendHostlink({ 0xC0, 1, 2, 0xC0 }) == 60);
    REQUIRE(b.out[42] == 'X');
    REQUIRE(b.sendHostlink({ 1, 2, 3 }) == 0);
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 0);
    REQUIRE(netHostlink_write(reply, sizeof(reply)) == -1);

    b.login();
    b.sendData(3, 5);
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 3);
    // Another program without a login does not get the answers
    REQUIRE(b.sendHostlink({ 0xC0, 1, 2, 0xC0 }, PEER_ID) == 60);
    REQUIRE(netHostlink_write(reply, sizeof(reply)) == sizeof(reply));
    REQUIRE(b.poll(10) == (42 + 19 + 3));
    REQUIRE(b.out[33] == (OWN_ID & 0xFF));
    REQUIRE(memcmp(b.out + 42 + 19, reply, 3) == 0);

    // A new password ends the session
    strcpy(state.settings.netPassword, "different");
    REQUIRE(netHostlink_write(reply, sizeof(reply)) == -1);
}

TEST_CASE("Network bridge tells who may only read", "[netbridge]")
{
    Bridge b;
    uint8_t buf[64];
    strcpy(state.settings.netReadPassword, "only look");

    b.login("only look");
    b.sendData(3, 5);
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 3);
    REQUIRE(netHostlink_readOnly());

    // What a reader left waiting never runs with the rights of the owner
    b.sendData(3, 6);
    b.login();
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 0);
    b.sendData(3, 7);
    REQUIRE(netHostlink_read(buf, sizeof(buf)) == 3);
    REQUIRE(buf[0] == 7);
    REQUIRE_FALSE(netHostlink_readOnly());
    state.settings.netReadPassword[0] = '\0';
}

TEST_CASE("Network bridge asks the services", "[netbridge]")
{
    Bridge b;

    REQUIRE(b.send(RADIO, 7, 30, 1) == (42 + 30));
    REQUIRE(b.out[42] == 1);
    REQUIRE(b.send(RADIO, 8, 30, 1) == (14 + 20 + 36));
    REQUIRE(b.refused(NETCARD_NO_PORT));

    // Not for the network behind the PC
    std::vector<uint8_t> other = frame(OWN_ID, RADIO, 7, 19, 9);
    other[29]++;
    other[25]--; // Its checksum
    b.poll(10);
    REQUIRE(netbridge_fromPc(other.data(), other.size(), b.out) == 0);
    // But the host link has its password
    other[36] = NETCARD_HOSTLINK_PORT >> 8;
    other[37] = NETCARD_HOSTLINK_PORT & 0xFF;
    strcpy(state.settings.netPassword, "password");
    memcpy(other.data() + 42, "RL\x01", 3);
    REQUIRE(netbridge_fromPc(other.data(), other.size(), b.out) > 0);

    segment.assign(20, 0x11);
    REQUIRE(b.poll(10) == 60);
    REQUIRE(b.out[23] == 6);
    REQUIRE(b.out[34] == 0x11);
    REQUIRE(b.poll(10) == 0);
}

TEST_CASE("Network bridge carries the host link", "[netbridge]")
{
    Bridge b;
    uint8_t buf[64];
    b.login();

    // Around the end of the buffer several times
    for (int i = 0; i < 30; i++) {
        REQUIRE(b.sendData(500, i) == 0);
        size_t got = 0;
        while (ssize_t n = netHostlink_read(buf, sizeof(buf))) {
            REQUIRE(buf[0] == i);
            REQUIRE(buf[n - 1] == i);
            got += n;
        }
        REQUIRE(got == 500);
    }

    // Too much at once: whole datagrams are dropped
    for (int i = 0; i < 6; i++)
        b.sendData(500, i);
    size_t total = 0;
    while (ssize_t n = netHostlink_read(buf, sizeof(buf)))
        total += n;
    REQUIRE(total == 2000);

    uint8_t reply[1090];
    memset(reply, 0x33, sizeof(reply));
    REQUIRE(netHostlink_write(reply, sizeof(reply)) == sizeof(reply));
    sleeps = 0;
    REQUIRE(netHostlink_write(reply, sizeof(reply)) == -1); // Nobody polls
    REQUIRE(sleeps == 500);
    REQUIRE(b.poll(10)
            == (NETCARD_UDP_OFFSET + NET_AUTH_DATA_OFFSET + sizeof(reply)));
    REQUIRE(memcmp(b.out + NETCARD_UDP_OFFSET + NET_AUTH_DATA_OFFSET, reply,
                   sizeof(reply))
            == 0);
    REQUIRE(b.out[36] == 0x13);
    REQUIRE(b.out[37] == 0x88);
    REQUIRE(netHostlink_write(reply, 2000) == -1);
}

TEST_CASE("Network bridge is safe when stopped", "[netbridge]")
{
    uint8_t buf[NETCARD_FRAME_MAX];
    struct dmrDataPacket pkt = {};

    {
        Bridge b;
        REQUIRE(netbridge_start(OWN_ID, MAC) == -EBUSY);
        b.send(PEER_ID, 7, 10);
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&pkt));
    }

    REQUIRE(netbridge_active() == false);
    netbridge_txDone(0);
    netbridge_rx(&pkt, OWN_ID);
    REQUIRE(netbridge_takeTx(&pkt) == false);
    REQUIRE(netbridge_poll(buf, 0) == 0);
    REQUIRE(netbridge_fromPc(buf, sizeof(buf), buf) == 0);
    REQUIRE(netHostlink_read(buf, 10) == 0);
    REQUIRE(netHostlink_write(buf, 10) == -1);

    // The result of a packet from before does not end one of now
    Bridge b;
    netbridge_txDone(-ETIMEDOUT);
    b.send(PEER_ID, 7, 10);
    REQUIRE(b.poll(1000) == 0);
    REQUIRE(netbridge_takeTx(&pkt));
}

TEST_CASE("Network bridge sends a long packet whole or not at all",
          "[netbridge]")
{
    Bridge b;

    // Three packets, then one of four fragments: too much
    for (uint8_t i = 1; i <= 3; i++)
        b.send(PEER_ID, 7, 10, i);
    REQUIRE(b.send(PEER_ID, 7, 1472, 9) == 0);
    REQUIRE(b.send(PEER_ID, 7, 900) == 0); // Two fragments fit

    const uint16_t lengths[] = { 38, 38, 38, 500, 448 };
    for (uint16_t len : lengths) {
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&b.pkt));
        REQUIRE(b.pkt.len == len);
        netbridge_txDone(0);
    }
    b.poll(1000);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

TEST_CASE("Network bridge gives packets for one transmission", "[netbridge]")
{
    Bridge b;

    REQUIRE(netbridge_takeNext(&b.pkt) == false);
    b.send(PEER_ID, 7, 10, 1);
    b.send(PEER_ID, 7, 20, 2);
    b.poll(1000);
    REQUIRE(netbridge_takeNext(&b.pkt) == false); // None on the air
    REQUIRE(netbridge_takeTx(&b.pkt));
    REQUIRE(b.pkt.len == 38);
    REQUIRE(netbridge_takeNext(&b.pkt));
    REQUIRE(b.pkt.len == 48);
    REQUIRE(netbridge_takeNext(&b.pkt) == false);

    // The end is that of the last one
    netbridge_txDone(0);
    b.poll(1000);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

TEST_CASE("Network bridge gives packets to confirm together", "[netbridge]")
{
    Bridge b;
    state.settings.usbNetTx = NETBRIDGE_TX_CONFIRMED;

    REQUIRE(netbridge_takeMore(&b.pkt) == false);
    for (uint8_t i = 1; i <= 3; i++)
        b.send(PEER_ID, 7, 10, i);
    b.send(PEER_ID + 1, 7, 10, 4);
    b.poll(1000);
    REQUIRE(netbridge_takeMore(&b.pkt) == false); // None on the air
    REQUIRE(netbridge_takeTx(&b.pkt));
    REQUIRE(netbridge_takeMore(&b.pkt));
    REQUIRE(b.pkt.data[30] == 2);
    REQUIRE(netbridge_takeMore(&b.pkt));
    REQUIRE(b.pkt.data[30] == 3);
    REQUIRE(netbridge_takeMore(&b.pkt) == false); // For another radio

    uint8_t next = 4;
    SECTION("all arrived")
    {
        netbridge_txDone(0);
    }
    SECTION("some given back")
    {
        netbridge_keep(2);
        netbridge_txDone(0);
        next = 3;
    }
    SECTION("the PC is told of each that failed")
    {
        netbridge_txDone(-ETIMEDOUT);
        for (int i = 0; i < 3; i++) {
            REQUIRE(b.poll(10) != 0);
            REQUIRE(b.refused(NETCARD_HOST_UNREACHABLE));
        }
    }

    for (; next <= 4; next++) {
        REQUIRE(b.poll(1000) == 0);
        REQUIRE(netbridge_takeTx(&b.pkt));
        REQUIRE(b.pkt.data[30] == next);
        netbridge_txDone(0);
    }
    b.poll(1000);
    REQUIRE(netbridge_takeTx(&b.pkt) == false);
}

static uint32_t get(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

TEST_CASE("Network bridge translates the addresses of the PC", "[netbridge]")
{
    static constexpr uint32_t PC = 0x0AB837FC;   // 10.184.55.252
    static constexpr uint32_t PEER = 0x0AB837FD; // 10.184.55.253
    static constexpr size_t SRC = 14 + 12;       // Of a frame
    Bridge b;

    netbridge_stop();
    state.settings.netAddress = NET_ADDRESS_PRIVATE;
    REQUIRE(netbridge_start(OWN_ID, MAC) == 0);

    // The frame of the test has 12.x addresses, and no UDP checksum
    std::vector<uint8_t> f = frame(OWN_ID, PEER_ID, 7, 40, 0x55);
    const std::vector<uint8_t> wire(f.begin() + 14, f.end());
    netAddress_toCable(f.data() + 14, f.size() - 14);
    REQUIRE(get(f.data() + SRC) == PC);
    REQUIRE(get(f.data() + SRC + 4) == PEER);

    SECTION("sent, and received")
    {
        REQUIRE(netbridge_fromPc(f.data(), f.size(), b.out) == 0);
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&b.pkt));
        REQUIRE(b.pkt.dst == PEER_ID);
        REQUIRE(get(b.pkt.data + 12) == (0x0C000000 | OWN_ID));
        REQUIRE(get(b.pkt.data + 16) == (0x0C000000 | PEER_ID));
        REQUIRE(inet_checksum(b.pkt.data, 20) == 0);
        netbridge_txDone(0);

        const std::vector<uint8_t> in = frame(PEER_ID, OWN_ID, 7, 40, 0x66);
        struct dmrDataPacket pkt = {};
        pkt.src = PEER_ID;
        pkt.dst = OWN_ID;
        pkt.sap = DMR_SAP_IP;
        pkt.len = in.size() - 14;
        memcpy(pkt.data, in.data() + 14, pkt.len);
        netbridge_rx(&pkt, OWN_ID);
        REQUIRE(b.poll(1000) == in.size());
        REQUIRE(get(b.out + SRC) == PEER);
        REQUIRE(get(b.out + SRC + 4) == PC);
        REQUIRE(inet_checksum(b.out + 14, 20) == 0);
    }
    SECTION("refused, with the addresses the PC knows")
    {
        level = -60;
        REQUIRE(netbridge_fromPc(f.data(), f.size(), b.out) == 0);
        REQUIRE(b.poll(11000) != 0);
        REQUIRE(b.refused(NETCARD_HOST_UNREACHABLE));
        REQUIRE(get(b.out + SRC + 4) == PC);
        REQUIRE(get(b.out + 42 + 12) == PC);
        REQUIRE(get(b.out + 42 + 16) == PEER);
        REQUIRE(inet_checksum(b.out + 34, 8 + 28) == 0);
    }
    SECTION("an address of the home network is not sent")
    {
        f[14 + 17] = 1; // 10.1.55.253
        f[14 + 10] = f[14 + 11] = 0;
        const uint16_t sum = inet_checksum(f.data() + 14, 20);
        f[14 + 10] = sum >> 8;
        f[14 + 11] = sum & 0xFF;
        REQUIRE(netbridge_fromPc(f.data(), f.size(), b.out) == 0);
        b.poll(1000);
        REQUIRE(netbridge_takeTx(&b.pkt) == false);
    }
    netAddress_set(NET_ADDRESS_ID, "", OWN_ID);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>

#include "core/inet.h"
#include "core/tcp.h"

static constexpr uint32_t RADIO = 0x0CFFFF01;
static constexpr uint32_t PC = 0x0C23373C;
static constexpr uint16_t PORT_APP = 80;
static constexpr uint16_t PORT_ECHO = 7;
static constexpr uint16_t PORT_DISCARD = 9;
static constexpr uint32_t ISN = 0xFFFFFF00; ///< Wraps within a block.

enum Flag : uint8_t { FIN = 1, SYN = 2, RST = 4, PSH = 8, ACK = 16 };

static uint32_t testRandom(void)
{
    return ISN;
}

static uint8_t testService(uint16_t port)
{
    switch (port) {
        case PORT_APP:
            return TCP_APP;
        case PORT_ECHO:
            return TCP_ECHO;
        case PORT_DISCARD:
            return TCP_DISCARD;
        default:
            return TCP_REFUSE;
    }
}

/// A segment, taken apart.
struct Segment {
    uint16_t src;
    uint16_t dst;
    uint32_t seq;
    uint32_t ack;
    uint8_t flags;
    uint16_t window;
    std::string data;
    std::string options;
};

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

static uint16_t checksum(const uint8_t *seg, const size_t len)
{
    uint8_t pseudo[12] = {
        PC >> 24, (PC >> 16) & 0xFF, (PC >> 8) & 0xFF, PC & 0xFF,
        RADIO >> 24, (RADIO >> 16) & 0xFF, (RADIO >> 8) & 0xFF, RADIO & 0xFF,
        0, 6, (uint8_t)(len >> 8), (uint8_t)len,
    };

    return inet_fold(inet_sum(inet_sum(0, pseudo, 12), seg, len));
}

static std::vector<uint8_t> build(const Segment &s)
{
    const size_t header = 20 + s.options.size();
    std::vector<uint8_t> b(header, 0);

    b[0] = s.src >> 8;
    b[1] = s.src;
    b[2] = s.dst >> 8;
    b[3] = s.dst;
    for (int i = 0; i < 4; i++) {
        b[4 + i] = s.seq >> (24 - 8 * i);
        b[8 + i] = s.ack >> (24 - 8 * i);
    }
    b[12] = (header / 4) << 4;
    b[13] = s.flags;
    b[14] = s.window >> 8;
    b[15] = s.window;
    memcpy(b.data() + 20, s.options.data(), s.options.size());
    b.insert(b.end(), s.data.begin(), s.data.end());
    const uint16_t sum = checksum(b.data(), b.size());
    b[16] = sum >> 8;
    b[17] = sum;
    return b;
}

static Segment parse(const uint8_t *p, const size_t len)
{
    REQUIRE(len >= 20);
    REQUIRE(checksum(p, len) == 0);
    const size_t header = (p[12] >> 4) * 4;
    Segment s;

    s.src = (p[0] << 8) | p[1];
    s.dst = (p[2] << 8) | p[3];
    s.seq = get32(p + 4);
    s.ack = get32(p + 8);
    s.flags = p[13];
    s.window = (p[14] << 8) | p[15];
    s.options = std::string((const char *)p + 20, header - 20);
    s.data = std::string((const char *)p + header, len - header);
    return s;
}

static std::vector<Segment> input(struct tcpServer &s, const uint32_t now,
                                  const std::vector<uint8_t> &bytes)
{
    uint8_t out[TCP_HEADER];
    std::vector<Segment> got;
    const size_t len = tcp_input(&s, PC, bytes.data(), bytes.size(), now, out);

    if (len != 0)
        got.push_back(parse(out, len));
    return got;
}

static std::vector<Segment> poll(struct tcpServer &s, const uint32_t now)
{
    uint8_t out[TCP_SEGMENT_MAX];
    std::vector<Segment> got;
    uint32_t peer = 0;
    size_t len;

    while ((len = tcp_poll(&s, now, out, &peer)) != 0) {
        REQUIRE(peer == PC);
        got.push_back(parse(out, len));
        REQUIRE(got.size() < 20);
    }
    return got;
}

/// The peer of one connection.
struct Client {
    struct tcpServer &s;
    uint32_t &now;
    uint16_t port;
    uint16_t src;
    uint32_t seq = 5000;
    uint32_t ack = 0;
    uint16_t window = 60000;

    Client(struct tcpServer &server, uint32_t &clock, uint16_t to,
           uint16_t from = 40000)
        : s(server), now(clock), port(to), src(from)
    {
    }

    Segment segment(const uint8_t flags, const std::string &data = "") const
    {
        return { src, port, seq, ack, flags, window, data, "" };
    }

    /// Send, count it as sent, and take the answers.
    std::vector<Segment> send(const uint8_t flags, const std::string &data = "")
    {
        std::vector<Segment> got = input(s, now, build(segment(flags, data)));
        seq += data.size() + ((flags & (SYN | FIN)) ? 1 : 0);
        for (const Segment &x : poll(s, now))
            got.push_back(x);
        return got;
    }

    std::vector<Segment> connect()
    {
        const std::vector<Segment> got = send(SYN);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == (SYN | ACK));
        REQUIRE(got[0].ack == seq);
        ack = got[0].seq + 1;
        return send(ACK);
    }

    /// Acknowledge all of these, which must follow each other.
    std::string take(const std::vector<Segment> &got)
    {
        std::string data;
        for (const Segment &x : got) {
            REQUIRE(x.dst == src);
            REQUIRE(x.seq == ack);
            data += x.data;
            ack += x.data.size() + ((x.flags & FIN) ? 1 : 0);
        }
        return data;
    }
};

struct Server {
    struct tcpServer s;
    struct tcpConn conns[TCP_CONNS];
    uint32_t now = 0xFFFFF000; ///< The tick wraps too.

    explicit Server(const struct tcpLink &link = tcp_cable)
    {
        tcp_init(&s, RADIO, testRandom, testService, &link, conns, TCP_CONNS);
    }
};

/// Put the next block into the connection.
static void write(struct tcpConn *c, const std::string &data, const bool last)
{
    REQUIRE(tcp_canSend(c));
    memcpy(c->buf, data.data(), data.size());
    tcp_send(c, data.size(), last);
}

static std::string pattern(const size_t len)
{
    std::string text;
    for (size_t i = 0; i < len; i++)
        text += (char)('a' + (i % 26));
    return text;
}

TEST_CASE("TCP opens a connection and tells its segment size", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);

    const std::vector<Segment> got = c.send(SYN);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].flags == (SYN | ACK));
    REQUIRE(got[0].seq == ISN);
    REQUIRE(got[0].ack == 5001);
    REQUIRE(got[0].window == TCP_BLOCK);
    REQUIRE(got[0].options == std::string("\x02\x04\x01\xCC", 4));
    REQUIRE(t.s.conns[0].state == TCP_SYN_RECEIVED);

    c.ack = ISN + 1;
    REQUIRE(c.send(ACK).empty());
    REQUIRE(t.s.conns[0].state == TCP_ESTABLISHED);
}

TEST_CASE("TCP resets what it does not know", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, 81);

    SECTION("A closed port")
    {
        const std::vector<Segment> got = c.send(SYN);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == (RST | ACK));
        REQUIRE(got[0].seq == 0);
        REQUIRE(got[0].ack == 5001);
    }
    SECTION("A connection it does not have")
    {
        c.port = PORT_APP;
        c.ack = 1234;
        const std::vector<Segment> got = c.send(ACK, "x");
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == RST);
        REQUIRE(got[0].seq == 1234);
    }
    SECTION("Never a reset")
    {
        REQUIRE(c.send(RST).empty());
        REQUIRE(c.send(RST | ACK).empty());
    }
    SECTION("A wrong acknowledgement of our SYN")
    {
        c.port = PORT_APP;
        c.send(SYN);
        c.ack = ISN + 2;
        const std::vector<Segment> got = c.send(ACK);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == RST);
        REQUIRE(t.s.conns[0].state == TCP_SYN_RECEIVED);
    }
}

TEST_CASE("TCP drops malformed segments", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    const std::vector<uint8_t> good = build(c.segment(SYN));

    SECTION("Wrong checksum")
    {
        for (size_t i = 0; i < good.size(); i++) {
            std::vector<uint8_t> bad = good;
            bad[i] ^= 0x10;
            REQUIRE(input(t.s, t.now, bad).empty());
        }
    }
    SECTION("Cut short")
    {
        for (size_t i = 0; i < good.size(); i++)
            REQUIRE(input(t.s, t.now, { good.begin(), good.begin() + i })
                        .empty());
    }
    SECTION("Header longer than the segment, or too short")
    {
        for (const uint8_t words : { 0, 4, 6, 15 }) {
            std::vector<uint8_t> bad = good;
            bad[12] = words << 4;
            bad[16] = bad[17] = 0;
            const uint16_t sum = checksum(bad.data(), bad.size());
            bad[16] = sum >> 8;
            bad[17] = sum;
            REQUIRE(input(t.s, t.now, bad).empty());
        }
    }
    REQUIRE(poll(t.s, t.now).empty());
    REQUIRE(t.s.conns[0].state == TCP_FREE);
}

TEST_CASE("TCP reads the segment size among broken options", "[tcp]")
{
    struct Case {
        std::string options;
        uint16_t mss;
    };
    const Case cases[] = {
        { std::string("\x02\x04\x05\xB4", 4), 1460 },
        { std::string("\x01\x01\x04\x02\x02\x04\x01\x00", 8), 256 },
        { std::string("\x02\x04\x00\x01", 4), 64 },
        { std::string("\x00\x02\x04\x05\xB4\x00\x00\x00", 8), 536 },
        { std::string("\x02\x00\x00\x00", 4), 536 },
        { std::string("\x08\xFF\x02\x04", 4), 536 },
        { std::string("\x01\x01\x01\x02", 4), 536 },
        { std::string("\x01\x01\x02\x04", 4), 536 },
    };

    for (const Case &x : cases) {
        Server t;
        Client c(t.s, t.now, PORT_APP);
        Segment syn = c.segment(SYN);
        syn.options = x.options;
        input(t.s, t.now, build(syn));
        REQUIRE(t.s.conns[0].mss == x.mss);
    }
}

TEST_CASE("TCP hands a request in pieces to the application", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();

    std::vector<Segment> got = c.send(ACK | PSH, "GET /");
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].ack == c.seq);
    REQUIRE(got[0].window == TCP_BLOCK - 5);
    c.send(ACK | PSH, " HTTP/1.0\r\n");
    REQUIRE(tcp_received(conn) == 16);
    REQUIRE(memcmp(conn->buf, "GET / HTTP/1.0\r\n", 16) == 0);
    REQUIRE_FALSE(tcp_canSend(conn));

    SECTION("Repeated and overlapping data is taken once")
    {
        c.seq -= 11;
        got = c.send(ACK, " HTTP/1.0\r\n");
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].ack == c.seq);
        REQUIRE(tcp_received(conn) == 16);
        c.seq -= 4;
        c.send(ACK, "1.0\r\nHost");
        REQUIRE(tcp_received(conn) == 21);
        REQUIRE(memcmp(conn->buf, "GET / HTTP/1.0\r\nHost", 20) != 0);
    }
    SECTION("Data that comes too early is not taken")
    {
        const uint32_t missing = c.seq;
        c.seq += 10;
        got = c.send(ACK, "later");
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].ack == missing);
        REQUIRE(tcp_received(conn) == 16);
    }
    SECTION("Data beyond the buffer is left for later")
    {
        const uint32_t start = c.seq;
        got = c.send(ACK, pattern(1000));
        REQUIRE(tcp_received(conn) == TCP_BLOCK);
        REQUIRE(got[0].ack == start + TCP_BLOCK - 16);
        REQUIRE(got[0].window == 0);
        // Read: the peer is told
        tcp_consume(conn, 300);
        REQUIRE(tcp_received(conn) == 160);
        got = poll(t.s, t.now);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].window == 300);
        REQUIRE(poll(t.s, t.now).empty());
    }
    SECTION("A FIN beyond the buffer is not taken")
    {
        c.send(ACK | FIN, pattern(1000));
        REQUIRE_FALSE(conn->peerDone);
        REQUIRE(conn->state == TCP_ESTABLISHED);
    }
}

TEST_CASE("TCP sends blocks one after the other and closes", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();
    c.send(ACK, "request");
    tcp_startSending(conn);

    // In two halves, so that the peer acknowledges at once
    const std::string first = pattern(TCP_BLOCK);
    write(conn, first, false);
    REQUIRE_FALSE(tcp_canSend(conn));
    std::vector<Segment> got = poll(t.s, t.now);
    REQUIRE(got.size() == 2);
    REQUIRE(got[0].data.size() == TCP_BLOCK / 2);
    REQUIRE(c.take(got) == first);
    REQUIRE(poll(t.s, t.now).empty());
    REQUIRE(c.send(ACK).empty());
    REQUIRE(tcp_canSend(conn));

    write(conn, "end", true);
    got = poll(t.s, t.now);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].flags == (ACK | PSH | FIN));
    REQUIRE(c.take(got) == "end");
    REQUIRE(conn->state == TCP_FIN_WAIT_1);
    REQUIRE_FALSE(tcp_canSend(conn));

    SECTION("The peer closes after us")
    {
        REQUIRE(c.send(ACK).empty());
        REQUIRE(conn->state == TCP_FIN_WAIT_2);
        got = c.send(ACK | FIN);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == ACK);
        REQUIRE(got[0].seq == c.ack);
        REQUIRE(got[0].ack == c.seq);
        REQUIRE(conn->state == TCP_TIME_WAIT);
        // Its FIN again: our last acknowledgement was lost
        c.seq--;
        REQUIRE(c.send(ACK | FIN).size() == 1);
        t.now += 2000;
        poll(t.s, t.now);
        REQUIRE(conn->state == TCP_FREE);
    }
    SECTION("The peer acknowledges and closes in one")
    {
        got = c.send(ACK | FIN);
        REQUIRE(got.size() == 1);
        REQUIRE(conn->state == TCP_TIME_WAIT);
    }
    SECTION("Both close at the same time")
    {
        const uint32_t all = c.ack;
        c.ack -= 1;
        got = c.send(ACK | FIN);
        REQUIRE(conn->state == TCP_CLOSING);
        REQUIRE(got.back().ack == c.seq);
        c.ack = all;
        c.send(ACK);
        REQUIRE(conn->state == TCP_TIME_WAIT);
    }
    SECTION("The peer never closes")
    {
        c.send(ACK);
        t.now += 5000;
        poll(t.s, t.now);
        REQUIRE(conn->state == TCP_FREE);
    }
}

TEST_CASE("TCP answers a peer that closed its side first", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();
    std::vector<Segment> got = c.send(ACK | FIN, "GET");
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].ack == c.seq);
    REQUIRE(conn->state == TCP_CLOSE_WAIT);
    REQUIRE(tcp_received(conn) == 3);

    tcp_startSending(conn);
    write(conn, "page", true);
    got = poll(t.s, t.now);
    REQUIRE(c.take(got) == "page");
    REQUIRE(conn->state == TCP_LAST_ACK);
    c.send(ACK);
    REQUIRE(conn->state == TCP_FREE);
}

TEST_CASE("TCP repeats what is not acknowledged", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();
    c.send(ACK, "x");
    tcp_startSending(conn);
    const std::string block = pattern(TCP_BLOCK);
    write(conn, block, true);
    const std::vector<Segment> first = poll(t.s, t.now);

    SECTION("All of it was lost")
    {
        t.now += 999;
        REQUIRE(poll(t.s, t.now).empty());
        t.now += 1;
        const std::vector<Segment> again = poll(t.s, t.now);
        REQUIRE(again.size() == 2);
        REQUIRE(again[0].seq == first[0].seq);
        REQUIRE((again[1].flags & FIN) != 0);
        REQUIRE(c.take(again) == block);
        // Twice as long the next time
        t.now += 1999;
        REQUIRE(poll(t.s, t.now).empty());
        t.now += 1;
        REQUIRE(poll(t.s, t.now).size() == 2);
    }
    SECTION("The second half was lost")
    {
        c.take({ first[0] });
        REQUIRE(c.send(ACK).empty());
        t.now += 1000;
        const std::vector<Segment> again = poll(t.s, t.now);
        REQUIRE(again.size() == 1);
        REQUIRE(c.take(again) == block.substr(TCP_BLOCK / 2));
        c.send(ACK);
        REQUIRE(conn->state == TCP_FIN_WAIT_2);
    }
    SECTION("An acknowledgement in the middle of a segment")
    {
        c.ack += 100;
        c.send(ACK);
        t.now += 1000;
        REQUIRE(c.take(poll(t.s, t.now)) == block.substr(100));
        c.send(ACK);
        REQUIRE(conn->state == TCP_FIN_WAIT_2);
    }
    SECTION("An acknowledgement of what was never sent")
    {
        c.ack += 5000;
        const std::vector<Segment> got = c.send(ACK);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].flags == ACK);
        REQUIRE(conn->state == TCP_FIN_WAIT_1);
    }
    SECTION("A peer that is gone")
    {
        size_t sent = 0;
        for (int i = 0; i < 60; i++) {
            t.now += 1000;
            sent += poll(t.s, t.now).size();
        }
        REQUIRE(conn->state == TCP_FREE);
        REQUIRE(sent <= 12);
    }
}

TEST_CASE("TCP repeats its SYN", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);

    REQUIRE(c.send(SYN).size() == 1);
    REQUIRE(poll(t.s, t.now).empty());
    t.now += 1000;
    std::vector<Segment> got = poll(t.s, t.now);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].flags == (SYN | ACK));
    // The peer repeats its own
    c.seq--;
    got = c.send(SYN);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].seq == ISN);
    REQUIRE(t.s.conns[1].state == TCP_FREE);
}

TEST_CASE("TCP keeps to the window of the peer", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();
    c.window = 100;
    c.send(ACK, "x");
    tcp_startSending(conn);
    const std::string block = pattern(300);
    write(conn, block, false);

    std::string data = c.take(poll(t.s, t.now));
    REQUIRE(data == block.substr(0, 100));
    c.window = 0;
    REQUIRE(c.send(ACK).empty());
    // It asks with a byte now and then
    t.now += 1000;
    const std::vector<Segment> probe = poll(t.s, t.now);
    REQUIRE(probe.size() == 1);
    REQUIRE(probe[0].data.size() == 1);
    REQUIRE(c.send(ACK).empty());
    c.window = 60000;
    data += c.take(c.send(ACK));
    if (data.size() < 300) {
        t.now += 2000;
        data += c.take(poll(t.s, t.now));
    }
    REQUIRE(data == block);
}

TEST_CASE("TCP believes only the reset it expects", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    c.connect();

    c.seq += 10;
    const std::vector<Segment> got = input(t.s, t.now, build(c.segment(RST)));
    REQUIRE(got.empty());
    REQUIRE(conn->state == TCP_ESTABLISHED);
    REQUIRE(poll(t.s, t.now).size() == 1);
    c.seq += 5000;
    input(t.s, t.now, build(c.segment(RST)));
    REQUIRE(conn->state == TCP_ESTABLISHED);
    c.seq -= 5010;
    input(t.s, t.now, build(c.segment(RST)));
    REQUIRE(conn->state == TCP_FREE);

    // A SYN into a connection does not end it either
    c.connect();
    c.send(SYN);
    REQUIRE(conn->state == TCP_ESTABLISHED);
}

TEST_CASE("TCP echo, also while it sends", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_ECHO);
    c.connect();

    std::vector<Segment> got = c.send(ACK, "one");
    REQUIRE(c.take(got) == "one");
    // More before the first is acknowledged
    c.ack -= 3;
    got = c.send(ACK, "two");
    c.ack += 3;
    REQUIRE(c.take(got) == "two");
    c.send(ACK);
    got = c.send(ACK, pattern(TCP_BLOCK));
    REQUIRE(c.take(got) == pattern(TCP_BLOCK));

    got = c.send(ACK | FIN, "bye");
    REQUIRE(c.take(got) == "bye");
    REQUIRE((got.back().flags & FIN) != 0);
    c.send(ACK);
    REQUIRE(t.s.conns[0].state == TCP_FREE);
}

TEST_CASE("TCP discard takes all and closes with the peer", "[tcp]")
{
    Server t;
    Client c(t.s, t.now, PORT_DISCARD);
    c.connect();

    for (int i = 0; i < 100; i++) {
        const std::vector<Segment> got = c.send(ACK, pattern(TCP_BLOCK));
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].ack == c.seq);
        REQUIRE(got[0].window == TCP_BLOCK);
    }
    const std::vector<Segment> got = c.send(ACK | FIN);
    REQUIRE((got.back().flags & FIN) != 0);
    c.take(got);
    c.send(ACK);
    REQUIRE(t.s.conns[0].state == TCP_FREE);
}

TEST_CASE("TCP with all places taken", "[tcp]")
{
    Server t;
    std::vector<Client> clients;

    for (uint16_t i = 0; i < TCP_CONNS; i++) {
        clients.emplace_back(t.s, t.now, PORT_APP, 40000 + i);
        clients.back().connect();
        clients.back().send(ACK, "x");
    }
    Client extra(t.s, t.now, PORT_APP, 50000);

    SECTION("A new one is not answered")
    {
        t.now += 1500;
        REQUIRE(extra.send(SYN).empty());
        // It comes again once there is room
        tcp_abort(&t.s.conns[1]);
        extra.seq--;
        REQUIRE(extra.send(SYN).size() == 1);
    }
    SECTION("A place being written to is not given away")
    {
        tcp_startSending(&t.s.conns[1]);
        tcp_hold(&t.s.conns[1]);
        clients[1].send(RST);
        REQUIRE(t.s.conns[1].state == TCP_FREE);
        REQUIRE(extra.send(SYN).empty());
        tcp_send(&t.s.conns[1], 5, false);
        REQUIRE(poll(t.s, t.now).empty());
        extra.seq--;
        REQUIRE(extra.send(SYN).size() == 1);
        REQUIRE(t.s.conns[1].fresh);
    }
    SECTION("One opened early and never used gives way")
    {
        tcp_abort(&t.s.conns[2]);
        Client early(t.s, t.now, PORT_APP, 51000);
        early.connect();
        REQUIRE(extra.send(SYN).empty());
        t.now += 1000;
        extra.seq--;
        REQUIRE(extra.send(SYN).size() == 1);
        REQUIRE(early.send(ACK, "GET")[0].flags == RST);
    }
    SECTION("Silent ones end")
    {
        t.now += 30000;
        poll(t.s, t.now);
        for (const struct tcpConn &c : t.conns)
            REQUIRE(c.state == TCP_FREE);
    }
}

TEST_CASE("TCP by radio sends as few segments as it can", "[tcp]")
{
    Server t(tcp_air);
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];

    c.connect();
    // The acknowledgement waits for the answer
    REQUIRE(c.send(ACK, pattern(300)).empty());
    tcp_startSending(conn);
    write(conn, pattern(TCP_BLOCK), true);
    const std::vector<Segment> got = poll(t.s, t.now);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].ack == c.seq);
    REQUIRE((got[0].flags & FIN) != 0);
    REQUIRE(c.take(got) == pattern(TCP_BLOCK));
    REQUIRE(c.send(ACK).empty());

    SECTION("But not for long")
    {
        Client other(t.s, t.now, PORT_APP, 40001);
        other.connect();
        REQUIRE(other.send(ACK, pattern(300)).empty());
        t.now += tcp_air.ackDelay - 1;
        REQUIRE(poll(t.s, t.now).empty());
        t.now += 1;
        const std::vector<Segment> late = poll(t.s, t.now);
        REQUIRE(late.size() == 1);
        REQUIRE(late[0].ack == other.seq);
        REQUIRE(poll(t.s, t.now + 1000).empty());
    }
    SECTION("A SYN that comes twice has one answer")
    {
        Client other(t.s, t.now, PORT_APP, 40001);
        REQUIRE(other.send(SYN).size() == 1);
        other.seq--;
        t.now += 1000;
        REQUIRE(other.send(SYN).empty());
        t.now += tcp_air.retryFirst - 1000;
        REQUIRE(poll(t.s, t.now).size() == 1);
    }
}

TEST_CASE("TCP adapts its repetition to the round trip", "[tcp]")
{
    Server t(tcp_air);
    Client c(t.s, t.now, PORT_APP);
    struct tcpConn *conn = &t.s.conns[0];
    static constexpr uint32_t TRIP = 7000;

    c.send(SYN);
    REQUIRE(conn->retry == 10000);
    c.ack = ISN + 1;
    t.now += TRIP;
    c.send(ACK);
    REQUIRE(conn->trip == TRIP);
    REQUIRE(conn->retry == (TRIP * 3));

    c.send(ACK, "x");
    tcp_startSending(conn);
    for (int i = 0; i < 30; i++) {
        write(conn, "block", false);
        REQUIRE(c.take(poll(t.s, t.now)) == "block");
        // Our own time on the air is not the peer's
        t.now += 3000;
        tcp_pause(&t.s, 3000);
        t.now += TRIP;
        c.send(ACK);
    }
    REQUIRE(conn->trip == TRIP);
    REQUIRE(conn->retry < (TRIP + 100));

    // A repeated one teaches nothing, and the longer time stays
    write(conn, "lost", false);
    const std::vector<Segment> first = poll(t.s, t.now);
    t.now += conn->retry;
    REQUIRE(poll(t.s, t.now).size() == 1);
    const uint32_t doubled = conn->retry;
    REQUIRE(doubled > (2 * TRIP - 100));
    c.take(first);
    c.send(ACK);
    REQUIRE(conn->trip == TRIP);
    REQUIRE(conn->retry == doubled);
}

TEST_CASE("TCP timers rest while the network does", "[tcp]")
{
    Server t(tcp_air);
    Client c(t.s, t.now, PORT_APP);
    c.connect();

    for (int i = 0; i < 10; i++) {
        t.now += tcp_air.silence;
        tcp_pause(&t.s, tcp_air.silence);
        REQUIRE(poll(t.s, t.now).empty());
        REQUIRE(t.s.conns[0].state == TCP_ESTABLISHED);
    }
    t.now += tcp_air.silence;
    poll(t.s, t.now);
    REQUIRE(t.s.conns[0].state == TCP_FREE);
}

/// What the other end of a connection of ours says.
static Segment fromPeer(const struct tcpConn &c, const uint8_t flags,
                        const uint32_t seq, const uint32_t ack)
{
    return { 80, c.port, seq, ack, flags, 1000, "", "" };
}

TEST_CASE("TCP connects by itself", "[tcp]")
{
    static constexpr uint32_t PEER_ISN = 0xFFFFFFFF;
    Server t(tcp_cableClient);
    struct tcpConn &c = t.conns[0];
    uint8_t inbox[TCP_BLOCK];

    tcp_connect(&t.s, &c, PC, 80, 50000, t.now);
    tcp_setInbox(&c, inbox, sizeof(inbox));
    const std::vector<Segment> syn = poll(t.s, t.now);
    REQUIRE(syn.size() == 1);
    REQUIRE(syn[0].flags == SYN);
    REQUIRE(syn[0].src == 50000);
    REQUIRE(syn[0].dst == 80);
    REQUIRE(syn[0].options == std::string("\x02\x04\x01\xCC", 4));
    const uint32_t next = syn[0].seq + 1;

    SECTION("An answer to something else is reset, and changes nothing")
    {
        for (const uint8_t flags : { (uint8_t)ACK, (uint8_t)(SYN | ACK) }) {
            const std::vector<Segment> got =
                input(t.s, t.now, build(fromPeer(c, flags, 9, next + 5)));
            REQUIRE(got.size() == 1);
            REQUIRE(got[0].flags == RST);
            REQUIRE(got[0].seq == next + 5);
        }
        input(t.s, t.now, build(fromPeer(c, RST, 9, 0)));
        input(t.s, t.now, build(fromPeer(c, RST | ACK, 9, next - 1)));
        REQUIRE(c.state == TCP_SYN_SENT);
    }
    SECTION("Refused")
    {
        input(t.s, t.now, build(fromPeer(c, RST | ACK, 0, next)));
        REQUIRE(c.state == TCP_FREE);
        REQUIRE(c.ended == TCP_END_RESET);
    }
    SECTION("Accepted; then it reads and writes as it likes")
    {
        input(t.s, t.now, build(fromPeer(c, SYN | ACK, PEER_ISN, next)));
        REQUIRE(c.state == TCP_ESTABLISHED);
        write(&c, "one", false);
        std::vector<Segment> got = poll(t.s, t.now);
        REQUIRE(got.size() == 1);
        REQUIRE(got[0].data == "one");
        REQUIRE(got[0].ack == PEER_ISN + 1);

        // Data while ours is not acknowledged
        Segment data = fromPeer(c, ACK, PEER_ISN + 1, next);
        data.data = "two";
        input(t.s, t.now, build(data));
        REQUIRE(tcp_received(&c) == 3);
        REQUIRE(memcmp(inbox, "two", 3) == 0);
        REQUIRE(tcp_canSend(&c) == false);
        tcp_consume(&c, 3);
        input(t.s, t.now, build(fromPeer(c, ACK, PEER_ISN + 4, next + 3)));
        REQUIRE(tcp_canSend(&c));

        tcp_reset(&c);
        tcp_reset(&c);
        got = poll(t.s, t.now);
        REQUIRE(got.size() == 1);
        REQUIRE((got[0].flags & RST) != 0);
        REQUIRE(got[0].seq == next + 3);
        REQUIRE(c.state == TCP_FREE);
    }
}

TEST_CASE("TCP survives random segments", "[tcp]")
{
    Server t;
    uint32_t x = 1;
    const auto next = [&x]() {
        x = x * 1103515245U + 12345U;
        return x >> 8;
    };

    for (int i = 0; i < 200000; i++) {
        struct tcpConn *c = &t.s.conns[next() % TCP_CONNS];
        static const uint16_t ports[] = { PORT_APP, PORT_ECHO, PORT_DISCARD };
        Segment s = { (uint16_t)(40000 + (next() % 4)), ports[next() % 3],
                      c->peerNext + (next() % 8) - 4,
                      c->blockSeq + (next() % 500) - 4,
                      (uint8_t)((next() % 4) ? (uint32_t)ACK : next()),
                      (uint16_t)(next() % 600), pattern(next() % 600), "" };
        if ((next() % 8) == 0)
            s.flags |= FIN;
        input(t.s, t.now, build(s));

        if (tcp_received(c) > 100)
            tcp_startSending(c);
        if (tcp_canSend(c))
            write(c, pattern(next() % TCP_BLOCK), (next() % 4) == 0);
        poll(t.s, t.now);
        for (const struct tcpConn &conn : t.conns)
            REQUIRE(conn.len <= TCP_BLOCK);
        t.now += next() % 300;
    }
}

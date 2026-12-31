/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/dmr_net.h"
#include "core/inet.h"
#include "core/state.h"
#include "protocols/data/dmr_icmp.h"
#include "protocols/data/dmr_udp.h"
#include "rtx/rtx.h"

static constexpr uint32_t OWN = 2308093;
static constexpr uint32_t OTHER = 2308094;

/**
 * A DMR channel that is quiet, and time.
 */
struct Bench {
    static uint32_t now; ///< One clock: the module keeps times.
    struct dmrDataPacket pkt = {};

    Bench()
    {
        state.channel.mode = OPMODE_DMR;
        state.channel.rx_only = false;
        state.txDisable = false;
        state.settings.dmr_id = OWN;
        state.settings.sqlDbm = 10; // The level is 0 without a radio
        state.settings.dmrPingReply = 0;
        dmrNet_close();
    }

    ~Bench()
    {
        dmrNet_close();
    }

    /// Time goes on; true if a packet is sent in it.
    bool run(uint32_t ms)
    {
        for (uint32_t end = now + ms; now < end; now += 25) {
            dmrNet_poll(now);
            if (dmrNet_takeTx(&pkt, OWN, now))
                return true;
        }
        return false;
    }

    /// The other radio answers the packet sent.
    void answer()
    {
        struct dmrDataPacket reply = pkt;
        dmrIcmp_reply(&reply);
        dmrNet_rx(&reply, OWN, now);
    }

    static struct dmrPingStatus status()
    {
        struct dmrPingStatus st;
        dmrNet_status(&st);
        return st;
    }
};

uint32_t Bench::now = 1000;

TEST_CASE("Echo packets match one computed elsewhere", "[dmr][net]")
{
    // 12.35.55.253 to 12.35.55.254, id 0x1234, seq 1, data 00 01;
    // checksums from a separate Python calculation (RFC 1071)
    static const uint8_t expected[] = {
        0x45, 0x00, 0x00, 0x1E, 0x00, 0x01, 0x00, 0x00, 0x40, 0x01,
        0xF2, 0x9D, 0x0C, 0x23, 0x37, 0xFD, 0x0C, 0x23, 0x37, 0xFE,
        0x08, 0x00, 0xE5, 0xC9, 0x12, 0x34, 0x00, 0x01, 0x00, 0x01,
    };
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 0x1234, 1 };
    struct dmrDataPacket pkt;

    dmrIcmp_request(&pkt, OWN, OTHER, &echo, 2);
    REQUIRE(pkt.len == sizeof(expected));
    REQUIRE(memcmp(pkt.data, expected, sizeof(expected)) == 0);

    struct dmrEcho read;
    REQUIRE(dmrIcmp_parse(&pkt, &read));
    REQUIRE(read.type == DMR_ICMP_ECHO);
    REQUIRE(read.id == 0x1234);
    REQUIRE(read.seq == 1);

    // Every damaged byte is noticed
    for (size_t i = 0; i < pkt.len; i++) {
        struct dmrDataPacket bad = pkt;
        bad.data[i] ^= 0x10;
        CAPTURE(i);
        REQUIRE_FALSE(dmrIcmp_parse(&bad, &read));
    }

    dmrIcmp_reply(&pkt);
    REQUIRE(pkt.src == OTHER);
    REQUIRE(pkt.dst == OWN);
    REQUIRE(dmrIcmp_parse(&pkt, &read));
    REQUIRE(read.type == DMR_ICMP_ECHO_REPLY);
    REQUIRE(read.seq == 1);
}

TEST_CASE("Echo packets of every size", "[dmr][net]")
{
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 7, 9 };
    struct dmrEcho read;
    struct dmrDataPacket pkt;

    for (size_t len = 0; len <= DMR_ICMP_DATA_MAX; len++) {
        dmrIcmp_request(&pkt, OWN, OTHER, &echo, len);
        REQUIRE(dmrIcmp_parse(&pkt, &read));
        // Cut short on the way
        pkt.len--;
        REQUIRE_FALSE(dmrIcmp_parse(&pkt, &read));
    }
}

TEST_CASE("Stations are typed as an ID or an address", "[dmr][net]")
{
    REQUIRE(dmrNet_station("2308093") == OWN);
    REQUIRE(dmrNet_station("12.35.55.253") == OWN);
    REQUIRE(dmrNet_station("16777215") == 0xFFFFFF);
    for (const char *bad :
         { "", "0", "16777216", "99999999999999", "12", ".", "12.1.2",
           "12.1.2.", "12.1.2.256", "13.1.2.3", "12.1.2.3.4", "1a" }) {
        CAPTURE(bad);
        if (strcmp(bad, "12") != 0)
            REQUIRE(dmrNet_station(bad) == 0);
    }
    REQUIRE(dmrNet_station("12") == 12);
}

TEST_CASE("A series of pings", "[dmr][net]")
{
    Bench radio;
    REQUIRE(dmrNet_open() == 0);
    REQUIRE(dmrNet_ping(OTHER, 3, 32, radio.now) == 0);

    REQUIRE(radio.run(1000));
    REQUIRE(radio.pkt.dst == OTHER);
    REQUIRE(radio.pkt.len == (DMR_ICMP_HEADER_BYTES + 32));
    REQUIRE_FALSE(radio.run(600));
    radio.answer();
    REQUIRE(Bench::status().answers == 1);
    REQUIRE(Bench::status().lastMs == 600);
    // The same answer again counts once
    radio.answer();
    REQUIRE(Bench::status().answers == 1);

    // The second is lost; its answer comes too late
    REQUIRE(radio.run(3000));
    const struct dmrDataPacket second = radio.pkt;
    REQUIRE(radio.run(DMR_NET_TIMEOUT_MS + 3000));
    REQUIRE(Bench::status().lost == 1);
    const struct dmrDataPacket third = radio.pkt;
    radio.pkt = second;
    radio.answer();
    REQUIRE(Bench::status().answers == 1);

    radio.pkt = third;
    radio.run(1000);
    radio.pkt = third;
    radio.answer();
    const struct dmrPingStatus st = Bench::status();
    REQUIRE(st.state == DMR_PING_DONE);
    REQUIRE(st.error == 0);
    REQUIRE(st.sent == 3);
    REQUIRE(st.answers == 2);
    REQUIRE(st.lost == 1);
    REQUIRE(st.minMs == 600);
    REQUIRE(st.maxMs >= 1000);
    REQUIRE(st.sumMs == (st.minMs + st.maxMs));
    REQUIRE_FALSE(radio.run(30000));
}

/// An ICMP error of a radio about a packet.
static struct dmrDataPacket icmpError(const struct dmrDataPacket &about,
                                      const uint8_t type, const uint32_t from)
{
    struct dmrDataPacket pkt;
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 0, 0 };

    dmrIcmp_request(&pkt, from, OWN, &echo, DMR_ICMP_HEADER_BYTES);
    memcpy(pkt.data + DMR_ICMP_HEADER_BYTES, about.data, DMR_ICMP_HEADER_BYTES);
    pkt.data[20] = type;
    pkt.data[22] = pkt.data[23] = 0;
    const uint16_t sum = inet_checksum(pkt.data + 20, pkt.len - 20);
    pkt.data[22] = sum >> 8;
    pkt.data[23] = sum & 0xFF;
    return pkt;
}

TEST_CASE("Errors about a ping end the wait for it", "[dmr][net]")
{
    static constexpr uint32_t ROUTER = 1234567;
    Bench radio;
    REQUIRE(dmrNet_open() == 0);
    REQUIRE(dmrNet_ping(OTHER, 2, 32, radio.now) == 0);
    REQUIRE(radio.run(1000));
    const struct dmrDataPacket ping = radio.pkt;
    struct dmrDataPacket error = icmpError(ping, DMR_ICMP_UNREACHABLE, ROUTER);

    SECTION("Unreachable")
    {
        dmrNet_rx(&error, OWN, radio.now);
        REQUIRE(Bench::status().lost == 1);
        REQUIRE(Bench::status().loss == DMR_PING_UNREACHABLE);
        // The next one goes on, and the error counts once
        REQUIRE(radio.run(3000));
        dmrNet_rx(&error, OWN, radio.now);
        REQUIRE(Bench::status().lost == 1);
    }
    SECTION("Time exceeded")
    {
        error = icmpError(ping, DMR_ICMP_TIME_EXCEEDED, ROUTER);
        dmrNet_rx(&error, OWN, radio.now);
        REQUIRE(Bench::status().loss == DMR_PING_TIME_EXCEEDED);
    }
    SECTION("Redirect and source quench do nothing")
    {
        for (const uint8_t type : { 4, 5 }) {
            error = icmpError(ping, type, ROUTER);
            dmrNet_rx(&error, OWN, radio.now);
        }
        REQUIRE(Bench::status().lost == 0);
    }
    SECTION("Not about this ping, cut short or changed")
    {
        for (size_t i = 0; i < error.len; i++) {
            struct dmrDataPacket bad = error;
            bad.data[i] ^= 0x04;
            dmrNet_rx(&bad, OWN, radio.now);
            bad = error;
            bad.len = i;
            dmrNet_rx(&bad, OWN, radio.now);
        }
        struct dmrDataPacket other = ping;
        other.data[27]++; // Its sequence number
        error = icmpError(other, DMR_ICMP_UNREACHABLE, ROUTER);
        dmrNet_rx(&error, OWN, radio.now);
        other = ping;
        other.data[19]++; // To whom
        error = icmpError(other, DMR_ICMP_UNREACHABLE, ROUTER);
        dmrNet_rx(&error, OWN, radio.now);
        REQUIRE(Bench::status().lost == 0);
        REQUIRE(Bench::status().state == DMR_PING_SENT);
    }
}

TEST_CASE("Pings wait for a quiet channel", "[dmr][net]")
{
    Bench radio;
    REQUIRE(dmrNet_open() == 0);
    state.settings.sqlDbm = -110; // Under the level: busy
    REQUIRE(dmrNet_ping(OTHER, 1, 0, radio.now) == 0);
    REQUIRE_FALSE(radio.run(20000));
    state.settings.sqlDbm = 10;
    REQUIRE(radio.run(500));
}

TEST_CASE("Pings are not sent where they may not", "[dmr][net]")
{
    Bench radio;
    REQUIRE(dmrNet_open() == 0);
    REQUIRE(dmrNet_ping(OWN, 1, 0, 0) == -EINVAL);
    REQUIRE(dmrNet_ping(0, 1, 0, 0) == -EINVAL);
    REQUIRE(dmrNet_ping(OTHER, 1, DMR_ICMP_DATA_MAX + 1, 0) == -EINVAL);

    state.txDisable = true;
    REQUIRE(dmrNet_ping(OTHER, 1, 0, 0) == -EPERM);
    state.txDisable = false;
    state.channel.rx_only = true;
    REQUIRE(dmrNet_ping(OTHER, 1, 0, 0) == -EPERM);
    state.channel.rx_only = false;
    state.settings.dmr_id = 0;
    REQUIRE(dmrNet_ping(OTHER, 1, 0, 0) == -EADDRNOTAVAIL);
    state.settings.dmr_id = OWN;
    state.channel.mode = OPMODE_FM;
    REQUIRE(dmrNet_ping(OTHER, 1, 0, 0) == -ENOTSUP);
    state.channel.mode = OPMODE_DMR;

    // Changed on the way: the series ends
    REQUIRE(dmrNet_ping(OTHER, 5, 0, radio.now) == 0);
    REQUIRE(radio.run(1000));
    state.txDisable = true;
    REQUIRE_FALSE(radio.run(30000));
    REQUIRE(Bench::status().state == DMR_PING_DONE);
    REQUIRE(Bench::status().error == -EPERM);
    state.txDisable = false;

    REQUIRE(dmrNet_ping(OTHER, 5, 0, radio.now) == 0);
    dmrNet_stop();
    REQUIRE_FALSE(radio.run(5000));
}

TEST_CASE("Pings are answered only with the setting", "[dmr][net]")
{
    Bench radio;
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 5, 6 };
    struct dmrDataPacket request;
    struct dmrEcho read;
    dmrIcmp_request(&request, OTHER, OWN, &echo, 100);

    dmrNet_rx(&request, OWN, radio.now);
    REQUIRE_FALSE(radio.run(8000));

    // Also with the tools closed
    state.settings.dmrPingReply = 1;
    dmrNet_rx(&request, OWN, radio.now);
    REQUIRE(radio.run(1000));
    REQUIRE(dmrIcmp_parse(&radio.pkt, &read));
    REQUIRE(read.type == DMR_ICMP_ECHO_REPLY);
    REQUIRE(read.id == 5);
    REQUIRE(radio.pkt.dst == OTHER);
    REQUIRE(radio.pkt.len == request.len);
    REQUIRE_FALSE(radio.run(8000));

    // Not for others, nor what a repeater sends back of ours
    dmrIcmp_request(&request, OTHER, OWN + 5, &echo, 0);
    dmrNet_rx(&request, OWN, radio.now);
    dmrIcmp_request(&request, OWN, OTHER, &echo, 0);
    dmrNet_rx(&request, OWN, radio.now);
    REQUIRE_FALSE(radio.run(8000));

    // Not with TX off, and not later either
    dmrIcmp_request(&request, OTHER, OWN, &echo, 0);
    state.txDisable = true;
    dmrNet_rx(&request, OWN, radio.now);
    REQUIRE_FALSE(radio.run(100));
    state.txDisable = false;
    REQUIRE_FALSE(radio.run(8000));

    // Nor when the channel was busy for too long
    state.settings.sqlDbm = -110;
    dmrNet_rx(&request, OWN, radio.now);
    REQUIRE_FALSE(radio.run(8000));
    state.settings.sqlDbm = 10;
    REQUIRE_FALSE(radio.run(8000));
}

TEST_CASE("The packets heard are listed, newest first", "[dmr][net]")
{
    Bench radio;
    struct dmrHeard heard[DMR_NET_HEARD];
    struct dmrDataPacket pkt = {};

    REQUIRE(dmrNet_heard(heard) == 0);
    REQUIRE(dmrNet_open() == 0);
    REQUIRE(dmrNet_heard(heard) == 0);

    for (uint32_t i = 1; i <= 6; i++) {
        dmrUdp_wrap(&pkt, i, i, 9, 4000 + i, 1);
        dmrNet_rx(&pkt, OWN, radio.now);
    }
    REQUIRE(dmrNet_heard(heard) == DMR_NET_HEARD);
    REQUIRE(heard[0].src == 6);
    REQUIRE(heard[0].port == 4006);
    REQUIRE(heard[0].protocol == 17);
    REQUIRE(heard[3].src == 3);

    // A header that points past the end
    pkt.data[0] = 0x4F;
    pkt.len = 24;
    dmrNet_rx(&pkt, OWN, radio.now);
    dmrNet_heard(heard);
    REQUIRE(heard[0].protocol == 0);
    REQUIRE(heard[0].port == 0);
}

TEST_CASE("A ping is answered whatever the clock says", "[dmr][net]")
{
    // Half of the range of the clock away from the last look, 25 days
    Bench::now += 0x80000000U;
    Bench b;
    state.settings.dmrPingReply = 1;

    struct dmrDataPacket request;
    const struct dmrEcho echo = { DMR_ICMP_ECHO, 0x1234, 1 };
    dmrIcmp_request(&request, OTHER, OWN, &echo, 32);
    dmrNet_rx(&request, OWN, Bench::now);

    REQUIRE(b.run(1000));
    REQUIRE(b.pkt.dst == OTHER);
}

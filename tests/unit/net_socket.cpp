/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstring>
#include <string>

#include "far_station.hpp"

static struct netSocketStatus status()
{
    struct netSocketStatus s;
    netSocket_status(&s);
    return s;
}

static bool isOver()
{
    return status().state >= NET_SOCKET_DONE;
}

static void take(std::string &to)
{
    char buf[100];
    size_t len;
    while ((len = netSocket_read(buf, sizeof(buf))) > 0)
        to.append(buf, len);
}

static uint8_t linkOf(const bool air)
{
    return air ? NET_LINK_AIR : NET_LINK_USB;
}

/// The host of the far station, as a user types it.
static const char *hostOf(const bool air)
{
    return air ? "10.184.55.254" : "10.184.55.253";
}

/// Fetch a page of the web server.
static std::string fetch(FarStation &far, const std::string &host,
                         const uint32_t ms)
{
    // The name of the far station: the server here has the ID of this one
    const std::string request = "GET /radio/ HTTP/1.1\r\nHost: "
                              + std::string(far.byAir() ? "12.35.55.254" :
                                                          "10.184.55.253")
                              + "\r\n\r\n";
    std::string got;
    size_t sent = 0;

    REQUIRE(netSocket_connect(host.c_str(), 80, NET_SOCKET_TCP) == 0);
    far.until(
        [&]() {
            if (status().canWrite && (sent < request.size()))
                sent += netSocket_write(request.data() + sent,
                                        request.size() - sent);
            take(got);
            return isOver() && !status().unread;
        },
        ms);
    return got;
}

TEST_CASE("The radio fetches a page of another radio", "[net_socket]")
{
    const bool air = GENERATE_COPY(false, true);
    const uint32_t loss = GENERATE(0, 10, 25);
    FarStation far(air, loss);
    const char *host = hostOf(air);
    CAPTURE(air, loss);

    REQUIRE(netSocket_open(linkOf(air)) == 0);
    const uint32_t start = AirChannel::now;
    const std::string got = fetch(far, host, 900000);
    INFO(got);
    REQUIRE(status().state == NET_SOCKET_DONE);
    REQUIRE(got.find("HTTP/1.1 200 OK") == 0);
    REQUIRE(got.find("<h1>") != std::string::npos);
    if (loss == 0)
        REQUIRE((AirChannel::now - start) < (air ? 25000U : 1000U));

    // Afterwards the channel is silent
    netSocket_close();
    far.run(60000);
    const uint32_t before = far.channel.sent;
    far.run(600000);
    REQUIRE(far.channel.sent == before);
}

TEST_CASE("Many bytes both ways at once", "[net_socket]")
{
    const bool air = GENERATE_COPY(false, true);
    const uint32_t loss = GENERATE(0, 10);
    FarStation far(air, loss);
    std::string text;
    for (int i = 0; i < 400; i++)
        text += std::to_string(i * 7919) + " ";

    REQUIRE(netSocket_open(linkOf(air)) == 0);
    REQUIRE(netSocket_connect(hostOf(air), 7, NET_SOCKET_TCP) == 0);
    std::string got;
    size_t sent = 0;
    far.until(
        [&]() {
            if (status().canWrite && (sent < text.size()))
                sent += netSocket_write(text.data() + sent, text.size() - sent);
            take(got);
            return (got.size() >= text.size()) || isOver();
        },
        3600000);
    REQUIRE(got == text);
    REQUIRE(status().state == NET_SOCKET_OPEN);
}

TEST_CASE("Silence does not end a connection of the user", "[net_socket]")
{
    FarStation far(true, 0);
    std::string heard;
    far.onData = [&](const std::string &data) { heard += data; };

    REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
    REQUIRE(netSocket_connect("2308094", FarStation::PORT_LINES, NET_SOCKET_TCP)
            == 0);
    REQUIRE(far.until([]() { return status().canWrite; }, 30000));
    far.run(60000);
    const uint32_t before = far.channel.sent;
    far.run(200000);
    // Nothing is transmitted meanwhile
    REQUIRE(far.channel.sent == before);
    REQUIRE(status().state == NET_SOCKET_OPEN);
    REQUIRE(netSocket_write("hello\r\n", 7) == 7);
    far.run(20000);
    REQUIRE(heard == "hello\r\n");
    far.say("welcome");
    far.run(20000);
    std::string got;
    take(got);
    REQUIRE(got == "welcome");

    SECTION("The other side closes")
    {
        far.hangUp = true;
        far.run(20000);
        REQUIRE(status().state == NET_SOCKET_DONE);
        REQUIRE(netSocket_write("x", 1) == -ENOTCONN);
        REQUIRE(
            far.until([&]() { return far.conns[0].state == TCP_FREE; }, 60000));
    }
    SECTION("This side closes: one reset, and it is over")
    {
        const uint32_t sent = far.channel.sent;
        netSocket_close();
        far.run(20000);
        REQUIRE(far.channel.sent == sent + 1);
        REQUIRE(far.conns[0].state == TCP_FREE);
        REQUIRE(netSocket_uses(NET_LINK_AIR) == false);
    }
    SECTION("Another mode ends it")
    {
        state.channel.mode = OPMODE_FM;
        far.run(1000);
        REQUIRE(status().state == NET_SOCKET_FAILED);
        REQUIRE(status().error == -ENETDOWN);
    }
}

TEST_CASE("Connections that do not come about", "[net_socket]")
{
    const bool air = GENERATE_COPY(false, true);
    FarStation far(air, 0);
    REQUIRE(netSocket_open(linkOf(air)) == 0);
    REQUIRE(netSocket_open(linkOf(air)) == -EBUSY);

    SECTION("Refused")
    {
        REQUIRE(netSocket_connect(hostOf(air), 99, NET_SOCKET_TCP) == 0);
        REQUIRE(far.until(isOver, 60000));
        REQUIRE(status().error == -ECONNREFUSED);
    }
    SECTION("Nobody there")
    {
        far.silent = true;
        REQUIRE(netSocket_connect(hostOf(air), 80, NET_SOCKET_TCP) == 0);
        REQUIRE(far.until(isOver, 300000));
        REQUIRE(status().error == -ETIMEDOUT);
        if (air)
            REQUIRE(far.channel.sent == 4);
    }
    SECTION("Not an address, or not there")
    {
        const auto connect = [](const char *host) {
            return netSocket_connect(host, 80, NET_SOCKET_TCP);
        };
        REQUIRE(connect("") == -EINVAL);
        REQUIRE(connect("a..b") == -EINVAL);
        REQUIRE(connect("0") == -EINVAL);
        REQUIRE(connect("99999999999") == -EINVAL);
        REQUIRE(connect(std::string(64, 'a').c_str()) == -EINVAL);
        REQUIRE(connect("127.0.0.1") == -EHOSTUNREACH);
        REQUIRE(connect("224.0.0.1") == -EHOSTUNREACH);
        REQUIRE(connect("10.184.255.1") == -EHOSTUNREACH);
        // A station needs the radio, the Internet the PC
        REQUIRE(connect(air ? "9.9.9.9" : "10.184.1.2") == -EHOSTUNREACH);
        REQUIRE(connect(air ? "2308093" : "2308094") == -EHOSTUNREACH);
    }
}

TEST_CASE("Names are looked up", "[net_socket]")
{
    const bool air = GENERATE_COPY(false, true);
    FarStation far(air, 0);
    far.names["radio.example"] = far.ip;
    if (air) {
        REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
        REQUIRE(netSocket_connect("radio.example", 80, NET_SOCKET_TCP)
                == -EDESTADDRREQ);
        netSocket_close();
        strcpy(state.settings.netDns, "2308094");
    }
    REQUIRE(netSocket_open(linkOf(air)) == 0);

    SECTION("Found, once")
    {
        const std::string got = fetch(far, "radio.example", 120000);
        REQUIRE(got.find("HTTP/1.1 200") == 0);
        fetch(far, "radio.example", 120000);
        REQUIRE(far.questions == 1);
    }
    SECTION("Not found")
    {
        REQUIRE(netSocket_connect("other.example", 80, NET_SOCKET_TCP) == 0);
        REQUIRE(far.until(isOver, 60000));
        REQUIRE(status().error == -ENOENT);
    }
    SECTION("No server")
    {
        far.silent = true;
        REQUIRE(netSocket_connect("radio.example", 80, NET_SOCKET_TCP) == 0);
        REQUIRE(far.until(isOver, 120000));
        REQUIRE(status().error == -EAGAIN);
        if (air)
            REQUIRE(far.channel.sent == 4);
    }
}

TEST_CASE("Datagrams", "[net_socket]")
{
    const bool air = GENERATE_COPY(false, true);
    FarStation far(air, 0);

    REQUIRE(netSocket_open(linkOf(air)) == 0);
    REQUIRE(netSocket_connect(hostOf(air), 7, NET_SOCKET_UDP) == 0);
    REQUIRE(far.until([]() { return status().canWrite; }, 1000));
    REQUIRE(netSocket_write("one", 3) == 3);
    REQUIRE(netSocket_write("two", 3) == 0);
    far.run(20000);
    std::string got;
    take(got);
    REQUIRE(got == "one");
    REQUIRE(netSocket_write("two", 3) == 3);
    far.run(20000);
    take(got);
    REQUIRE(got == "onetwo");
}

TEST_CASE("The limits of the transmitter hold", "[net_socket]")
{
    FarStation far(true, 0);

    SECTION("TX off")
    {
        state.txDisable = true;
        REQUIRE(netSocket_open(NET_LINK_AIR) == -EPERM);
        state.txDisable = false;
        REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
        REQUIRE(netSocket_connect("2308094", 80, NET_SOCKET_TCP) == 0);
        state.txDisable = true;
        far.run(300000);
        REQUIRE(far.channel.sent == 0);
        state.txDisable = false;
    }
    SECTION("The share of time")
    {
        state.settings.netAirShare = SCRIPT_TX_1_PERCENT;
        REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
        REQUIRE(netSocket_connect("2308094", 7, NET_SOCKET_TCP) == 0);
        const std::string block(400, 'x');
        for (int i = 0; i < 30000; i++) {
            netSocket_write(block.data(), block.size());
            far.step();
        }
        REQUIRE(status().limited);
        // 1 % of the window and of the five minutes, and the last one
        REQUIRE(far.channel.sentMs < 6000 + AirChannel::airtime(500));
    }
    SECTION("Only on the channel where the user asked")
    {
        REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
        REQUIRE(netSocket_connect("2308094", 80, NET_SOCKET_TCP) == 0);
        AirChannel::freq += 25000;
        far.run(60000);
        REQUIRE(far.channel.sent == 0);
        AirChannel::freq -= 25000;
    }
    SECTION("Services stay off")
    {
        // The client's memory is there, but nobody asked for a server
        state.settings.netServices = NET_SERVICES_TEST;
        REQUIRE(netSocket_open(NET_LINK_AIR) == 0);
        far.run(1000);
        REQUIRE(netAir_run(AirChannel::now) == NET_LINK_NONE);
    }
}

TEST_CASE("Nonsense from the network does no harm", "[net_socket]")
{
    FarStation far(false, 0);
    uint8_t bytes[600];

    REQUIRE(netSocket_open(NET_LINK_USB) == 0);
    REQUIRE(
        netSocket_connect(hostOf(false), FarStation::PORT_LINES, NET_SOCKET_TCP)
        == 0);
    srand(3);
    for (int i = 0; i < 100000; i++) {
        const size_t len = rand() % sizeof(bytes);
        for (size_t k = 0; k < len; k++)
            bytes[k] = rand();
        // Ports of the connection, to get beyond the first look
        if (len > 4) {
            bytes[0] = 0;
            bytes[1] = FarStation::PORT_LINES;
        }
        netSocket_tcp(far.ip, bytes, len, AirChannel::now);
        netSocket_udp(far.ip, 53, rand(), bytes, len);
        if ((i % 100) == 0)
            far.step();
    }
    REQUIRE(status().state == NET_SOCKET_OPEN);
}

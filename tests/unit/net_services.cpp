/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>

#include "core/net_services.h"
#include "core/settings.h"
#include "core/state.h"

#include "net_client.hpp"

static int udp(const uint16_t port, const std::string &data, std::string &out,
               const uint16_t from = 5000)
{
    uint8_t buf[NET_SERVICES_UDP_MAX];
    const int len = netServices_udp(NET_LINK_USB, from, port, (const uint8_t *)data.data(),
                                    data.size(), buf);
    out.assign((const char *)buf, (len > 0) ? len : 0);
    return len;
}

/// The radio on the network, with these services.
struct Services {
    explicit Services(const uint8_t which)
    {
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.netServices = which;
        state.time = { 12, 34, 56, 4, 31, 12, 26 };
        netServices_run(true, NetClient::clock());
    }
    ~Services()
    {
        netServices_run(false, NetClient::clock());
    }
};

TEST_CASE("Nothing answers while the services are off", "[net_services]")
{
    std::string out;

    for (const uint8_t level : { NET_SERVICES_OFF, NET_SERVICES_WEB }) {
        Services on(level);
        for (const uint16_t port : { 7, 9, 13, 19, 123, 4007 })
            REQUIRE(udp(port, "x", out) == -ECONNREFUSED);
        for (const uint16_t port : { 7, 9, 13, 19, 123, 4007 }) {
            NetClient client(port);
            REQUIRE(client.reset);
        }
    }
}

TEST_CASE("Small services over UDP", "[net_services]")
{
    Services on(NET_SERVICES_TEST);
    std::string out;

    REQUIRE(udp(7, "hello", out) == 5);
    REQUIRE(out == "hello");
    REQUIRE(udp(7, std::string(NET_SERVICES_UDP_MAX, 'x'), out)
            == NET_SERVICES_UDP_MAX);
    REQUIRE(udp(7, std::string(NET_SERVICES_UDP_MAX + 1, 'x'), out) == 0);
    REQUIRE(udp(9, "hello", out) == 0);
    REQUIRE(udp(13, "", out) > 0);
    REQUIRE(out == "2026-12-31 12:34:56 UTC\r\n");
    REQUIRE(udp(19, "", out) == -ECONNREFUSED);

    // An echo to an echo would never end
    for (const uint16_t from : { 7, 13, 17, 19 })
        REQUIRE(udp(7, "hello", out, from) == 0);
}

TEST_CASE("Time over SNTP", "[net_services]")
{
    Services on(NET_SERVICES_TEST);
    std::string request(48, '\0');
    std::string out;

    request[0] = 0x23;
    request.replace(40, 8, "ABCDEFGH");
    REQUIRE(udp(123, request, out) == 48);
    REQUIRE((uint8_t)out[0] == 0x24);
    REQUIRE(out.substr(24, 8) == "ABCDEFGH");
    uint32_t seconds = 0;
    for (int i = 40; i < 44; i++)
        seconds = (seconds << 8) | (uint8_t)out[i];
    REQUIRE((seconds - 2208988800U) == 1798720496U); // As date -d gives it

    REQUIRE(udp(123, request.substr(1), out) == 0);
    request[0] = 0x24;
    REQUIRE(udp(123, request, out) == 0);
    // The clock was never set
    request[0] = 0x23;
    state.time = {};
    REQUIRE(udp(123, request, out) == 48);
    REQUIRE((uint8_t)out[0] == 0xE4);
}

TEST_CASE("Small services over TCP", "[net_services]")
{
    Services on(NET_SERVICES_TEST);

    NetClient daytime(13);
    daytime.wait();
    REQUIRE(daytime.closed);
    REQUIRE(daytime.received == "2026-12-31 12:34:56 UTC\r\n");
    daytime.close();

    NetClient echo(7);
    std::string text;
    for (int i = 0; i < 100; i++)
        text += std::to_string(i) + " ";
    echo.write(text, 100);
    REQUIRE(echo.received == text);
    echo.close();
    REQUIRE(echo.closed);

    NetClient chargen(19);
    chargen.wait(500);
    REQUIRE(chargen.received.size() > 10000);
    REQUIRE(chargen.received.substr(0, 74)
            == " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ"
               "[\\]^_`abcdefg\r\n");
    REQUIRE(chargen.received.substr(74, 3) == "!\"#");
    chargen.close();
    chargen.wait();
    REQUIRE(chargen.closed);
    REQUIRE_FALSE(chargen.reset);
}

TEST_CASE("Services end with the network", "[net_services]")
{
    Services on(NET_SERVICES_TEST);
    NetClient echo(7);

    echo.write("one");
    REQUIRE(echo.received == "one");
    netServices_run(false, NetClient::clock());
    uint8_t out[TCP_SEGMENT_MAX];
    uint32_t dst;
    REQUIRE(netServices_poll(NET_LINK_USB, NetClient::clock(), out, &dst) == 0);
}

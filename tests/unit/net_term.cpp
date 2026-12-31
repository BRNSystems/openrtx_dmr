/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <string>

#include "core/hostlink.h"
#include "core/hostlink_net.h"
#include "core/net_shell.h"
#include "core/net_socket.h"
#include "core/net_term.h"

#include "far_station.hpp"

struct Term {
    FarStation far;
    const bool air;
    std::string heard;

    explicit Term(const bool byAir, const uint32_t loss = 0)
        : far(byAir, loss), air(byAir)
    {
        far.onData = [this](const std::string &data) { heard += data; };
    }

    ~Term()
    {
        netTerm_close();
    }

    int open(const uint8_t kind, const std::string &port = "")
    {
        const std::string host = (air ? "2308094" : "10.184.55.253") + port;
        const struct netTermTarget target = { host.c_str(), "me", "#ham", kind,
                                              (uint8_t)(air ? NET_LINK_AIR :
                                                              NET_LINK_USB) };
        return netTerm_open(&target);
    }

    void run(const uint32_t ms)
    {
        const uint32_t end = AirChannel::now + ms;
        far.until(
            [&]() {
                netTerm_poll(AirChannel::now);
                return AirChannel::now >= end;
            },
            ms + 100);
    }

    struct netTermView view() const
    {
        struct netTermView v;
        netTerm_view(&v);
        return v;
    }
};

TEST_CASE("Terminal with telnet", "[net_term]")
{
    const bool air = GENERATE(false, true);
    const uint32_t loss = GENERATE(0, 10);
    Term t(air, loss);

    REQUIRE(t.open(NET_TERM_TELNET) == 0);
    REQUIRE(t.view().open == false);
    t.run(air ? 60000 : 5000);
    REQUIRE(t.view().open);
    t.far.say("\xFF\xFB\x01Welcome\r\nlogin: ");
    t.run(air ? 60000 : 10000);
    REQUIRE(std::string(t.view().text) == "Welcome\nlogin: ");
    REQUIRE(t.heard == "\xFF\xFE\x01");
    REQUIRE(netTerm_say("bob"));
    t.run(air ? 60000 : 10000);
    REQUIRE(t.heard
            == "\xFF\xFE\x01"
               "bob\r\n");
    REQUIRE(std::string(t.view().text) == "Welcome\nlogin: \n> bob\n");

    t.far.hangUp = true;
    t.run(air ? 60000 : 10000);
    REQUIRE(t.view().over);
    REQUIRE(std::string(t.view().note) == "Closed");
    REQUIRE(netTerm_say("x") == false);
}

TEST_CASE("Terminal answers a challenge with the password", "[net_term]")
{
    Term t(true);
    const std::string challenge = "0123456789abcdef0123456789abcdef";

    REQUIRE(t.open(NET_TERM_TELNET) == 0);
    t.far.say("OpenRTX challenge: " + challenge + "\r\nPassword or answer: ");
    t.run(60000);
    REQUIRE(t.view().password);
    REQUIRE(netTerm_say("secret"));
    REQUIRE(t.view().password == false);
    t.run(60000);
    // HMAC-SHA256 made with Python's hmac module
    REQUIRE(t.heard == "876658779d86a55017700c165d8f3bf1\r\n");
    REQUIRE(std::string(t.view().text).find("secret") == std::string::npos);
}

TEST_CASE("Terminal with datagrams", "[net_term]")
{
    Term t(GENERATE(false, true));

    REQUIRE(t.open(NET_TERM_UDP, ":7") == 0);
    t.run(1000);
    REQUIRE(netTerm_say("hello"));
    REQUIRE(netTerm_say("more") == false);
    t.run(20000);
    REQUIRE(std::string(t.view().text) == "> hello\nhello");
}

TEST_CASE("Terminal with IRC", "[net_term]")
{
    Term t(true);

    REQUIRE(t.open(NET_TERM_IRC, ":23") == 0);
    t.run(30000);
    REQUIRE(t.heard == "NICK me\r\nUSER me 0 * :OpenRTX\r\n");
    t.heard.clear();
    t.far.say(":s 001 me :Hi\r\n:bob!u@h PRIVMSG #ham :hello\r\nPING :1\r\n");
    t.run(30000);
    REQUIRE(t.heard == "JOIN #ham\r\nPONG :1\r\n");
    REQUIRE(std::string(t.view().text) == "* You are me\n<bob> hello\n");
}

TEST_CASE("Terminal that cannot connect", "[net_term]")
{
    Term t(false);

    REQUIRE(t.open(NET_TERM_TCP, ":") == -EINVAL);
    REQUIRE(t.open(NET_TERM_TCP, ":0") == -EINVAL);
    REQUIRE(t.open(NET_TERM_TCP, ":65536") == -EINVAL);
    REQUIRE(t.open(NET_TERM_TCP, ":1x") == -EINVAL);
    REQUIRE(t.view().over);
    REQUIRE(t.open(NET_TERM_TCP, ":99") == 0);
    t.run(5000);
    REQUIRE(t.view().over);
    REQUIRE(std::string(t.view().note) == "Refused");
    // Again, over the old one
    REQUIRE(t.open(NET_TERM_TCP) == 0);
    t.run(5000);
    REQUIRE(t.view().open);
}

TEST_CASE("The connection of the PC over the host link", "[net_term]")
{
    Term t(true, 10);
    uint8_t resp[HOSTLINK_NET_BLOCK];
    size_t len = 0;
    const auto run = [&](const std::string &payload) {
        len = 0;
        return hostlink_netCommand((const uint8_t *)payload.data(),
                                   payload.size(), AirChannel::now, resp, &len);
    };
    const std::string open("\0\0\x17\0", 4);

    REQUIRE(run("") == -EINVAL);
    REQUIRE(run("\x02") == -ENOTCONN);
    REQUIRE(run(open) == -EINVAL);
    REQUIRE(run(std::string("\0\2\x17\0x", 5)) == -EINVAL);
    REQUIRE(run(open + std::string(64, 'x')) == -EINVAL);
    REQUIRE(run(open + "2308094") == 0);
    // A screen does not get it meanwhile
    REQUIRE(t.open(NET_TERM_TELNET) == -EBUSY);

    t.run(50000);
    REQUIRE(run("\x01") == 0);
    REQUIRE(len == 4);
    REQUIRE(resp[0] == NET_SOCKET_OPEN);
    REQUIRE((resp[1] & HOSTLINK_NET_CAN_WRITE) != 0);
    REQUIRE(run("\x03hello") == 0);
    REQUIRE(resp[0] == 5);
    t.far.say("there");
    t.run(50000);
    REQUIRE(t.heard == "hello");
    REQUIRE(run("\x02") == 0);
    REQUIRE(std::string((const char *)resp, len) == "there");

    // Forgotten by the PC
    hostlink_netTick(AirChannel::now + HOSTLINK_NET_MS - 1);
    REQUIRE(run("\x01") == 0);
    hostlink_netTick(AirChannel::now + HOSTLINK_NET_MS);
    REQUIRE(run("\x01") == -ENOTCONN);
    REQUIRE(t.open(NET_TERM_TELNET) == 0);
}

TEST_CASE("Errors have the numbers of Linux on the host link", "[net_term]")
{
    REQUIRE(hostlink_status(0) == HOSTLINK_OK);
    REQUIRE(hostlink_status(-EHOSTUNREACH) == -HOSTLINK_EHOSTUNREACH);
    REQUIRE(hostlink_status(-ECONNREFUSED) == -HOSTLINK_ECONNREFUSED);
    REQUIRE(hostlink_status(-ETIMEDOUT) == -HOSTLINK_ETIMEDOUT);
    REQUIRE(hostlink_status(-EMSGSIZE) == -HOSTLINK_EMSGSIZE);
    REQUIRE(hostlink_status(-EPIPE) == -HOSTLINK_EIO);
}

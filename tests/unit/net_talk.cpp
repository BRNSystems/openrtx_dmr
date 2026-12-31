/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/net_shell.h"
#include "core/net_talk.h"
#include "core/net_term.h"
#include "core/settings.h"
#include "core/state.h"

#include "net_client.hpp"

/// The radio on a network, with a password and these two servers.
struct Talks {
    Talks(const uint8_t shell, const bool chat)
    {
        memset(&state.settings, 0, sizeof(state.settings));
        state.settings.netShell = shell;
        state.settings.netChat = chat;
        state.settings.netChange = 1;
        strcpy(state.settings.netPassword, "secret");
        netServices_run(NET_LINK_USB, NetClient::clock());
    }
    ~Talks()
    {
        netServices_run(NET_LINK_NONE, NetClient::clock());
    }
};

/// Send a line and return what comes back.
static std::string ask(NetClient &client, const std::string &line,
                       const uint32_t ms = 100)
{
    client.received.clear();
    client.write(line + "\r\n");
    client.wait(ms);
    return client.received;
}

static std::string answerTo(const std::string &greeting,
                            const char *password = "secret")
{
    const std::string start = NET_SHELL_GREETING;
    const size_t at = greeting.rfind(start);
    REQUIRE(at != std::string::npos);
    const std::string challenge = greeting.substr(at + start.size(),
                                                  NET_SHELL_DIGITS);
    char answer[NET_SHELL_DIGITS + 1];
    netShell_answer(password, challenge.c_str(), answer);
    return answer;
}

TEST_CASE("The answer to a challenge", "[net_talk]")
{
    char answer[NET_SHELL_DIGITS + 1];

    // Made with Python's hmac module
    netShell_answer("secret", "0123456789abcdef0123456789abcdef", answer);
    REQUIRE(std::string(answer) == "876658779d86a55017700c165d8f3bf1");
}

TEST_CASE("Both servers are off by default", "[net_talk]")
{
    Talks on(NET_SHELL_OFF, false);
    state.settings.netServices = NET_SERVICES_WEB;

    REQUIRE(NetClient(23).reset);
    REQUIRE(NetClient(87).reset);

    // And the command line without a password
    state.settings.netShell = NET_SHELL_PLAIN;
    state.settings.netPassword[0] = '\0';
    REQUIRE(NetClient(23).reset);
}

TEST_CASE("Login with a challenge", "[net_talk]")
{
    Talks on(NET_SHELL_CHALLENGE, false);
    NetClient c(23);

    c.wait(100);
    REQUIRE(c.received.substr(c.received.size() - 8) == "Answer: ");
    // Neither as text, nor an old answer, nor a command
    const std::string old = answerTo(c.received);
    REQUIRE(ask(c, "secret").substr(0, 7) == "Wrong\r\n");
    REQUIRE(ask(c, old).substr(0, 7) == "Wrong\r\n");
    REQUIRE(ask(c, answerTo(c.received)) == "Welcome. Try help\r\n> ");
    REQUIRE(ask(c, "status").substr(0, 5) == "Mode ");
    REQUIRE(ask(c, "") == "> ");
    ask(c, "exit");
    REQUIRE(c.closed);
}

TEST_CASE("Login with the password as text", "[net_talk]")
{
    Talks on(NET_SHELL_PLAIN, false);
    NetClient c(23);

    // As a telnet client begins: options, all refused
    c.wait(100);
    c.received.clear();
    c.write("\xFF\xFD\x03\xFF\xFB\x18");
    c.wait(100);
    REQUIRE(c.received == "\xFF\xFC\x03\xFF\xFE\x18");
    REQUIRE(ask(c, "secret") == "Welcome. Try help\r\n> ");

    // One at a time
    NetClient other(23);
    other.wait(100);
    REQUIRE(other.received == "In use\r\n");
    REQUIRE(other.closed);
    REQUIRE(ask(c, "nothing") == "No such command, try help\r\n> ");
}

TEST_CASE("Wrong passwords have to wait", "[net_talk]")
{
    Talks on(NET_SHELL_PLAIN, false);

    {
        NetClient c(23);
        ask(c, "a");
        ask(c, "b");
        REQUIRE(ask(c, "c") == "Wrong\r\n");
        REQUIRE(c.closed);
        c.close();
    }
    NetClient c(23);
    c.wait(100);
    REQUIRE(ask(c, "secret") == "Wait 1 s\r\n");
    REQUIRE(c.closed);
    c.close();
    NetClient::clock() += 2000;
    NetClient d(23);
    d.wait(100);
    REQUIRE(ask(d, "secret").substr(0, 7) == "Welcome");
}

TEST_CASE("Commands of the command line", "[net_talk]")
{
    Talks on(NET_SHELL_PLAIN, false);
    NetClient c(23);
    ask(c, "secret");

    REQUIRE(ask(c, "get brightness") == "0\r\n> ");
    REQUIRE(ask(c, "  config  set  brightness 55 ") == "Wrong value\r\n> ");
    REQUIRE(ask(c, "config set brightness=55") == "OK\r\n> ");
    REQUIRE(state.settings.brightness == 55);
    REQUIRE(ask(c, "get brightness") == "55\r\n> ");
    REQUIRE(ask(c, "config set") == "Wrong value\r\n> ");

    // Secrets, and what may not come from the network
    REQUIRE(ask(c, "get net_password") == "No such setting\r\n> ");
    REQUIRE(ask(c, "get nothing") == "No such setting\r\n> ");
    REQUIRE(ask(c, "config set net_password=x") == "Not allowed\r\n> ");
    REQUIRE(ask(c, "config set net_shell=2") == "Not allowed\r\n> ");
    REQUIRE(ask(c, "ptt 5") == "Not allowed\r\n> ");
    REQUIRE(ask(c, "cw hello") == "Not allowed\r\n> ");
    REQUIRE(ask(c, "raw 1 2 3 4 5 6 7 8") == "Wrong value\r\n> ");

    state.settings.netChange = 0;
    REQUIRE(ask(c, "config set brightness=5")
            == "Changes are off in the menu\r\n> ");

    SECTION("A new password ends it")
    {
        strcpy(state.settings.netPassword, "other");
        c.wait(100);
        REQUIRE(c.closed);
    }
    SECTION("So does silence")
    {
        for (int i = 0; i < 590; i++) {
            NetClient::clock() += 995;
            c.wait(5);
        }
        REQUIRE(c.closed == false);
        NetClient::clock() += 20000;
        c.wait(10);
        REQUIRE(ask(c, "status") == "");
    }
}

TEST_CASE("Nothing changes by radio", "[net_talk]")
{
    Talks on(NET_SHELL_PLAIN, false);
    struct netShellSession s;
    struct netAuthLimit limit = {};
    struct netOutput out = {};
    char line[NET_TALK_LINE];

    netShell_start(&s, true, &out);
    const std::string answer = answerTo(std::string(out.buf, out.len));
    const auto say = [&](const std::string &text) {
        out.len = 0;
        strcpy(line, text.c_str());
        REQUIRE(netShell_line(&s, &limit, line, 0, &out));
        return std::string(out.buf, out.len);
    };
    REQUIRE(say("secret").substr(0, 5) == "Wrong");
    REQUIRE(say(answerTo(std::string(out.buf, out.len))).substr(0, 7)
            == "Welcome");
    REQUIRE(say("config set brightness=5") == "Not by radio\r\n> ");
    REQUIRE(say("get brightness") == "Not by radio\r\n> ");
    REQUIRE(say("status").substr(0, 5) == "Mode ");
    REQUIRE(answer.size() == NET_SHELL_DIGITS);
}

TEST_CASE("Chat room", "[net_talk]")
{
    Talks on(NET_SHELL_OFF, true);
    NetClient a(87);
    NetClient b(87);

    ask(a, "");
    b.wait(100);
    REQUIRE(ask(a, "(radio)").substr(0, 8) == "Letters ");
    REQUIRE(ask(a, "anna") == "* Here: anna\r\n");
    REQUIRE(ask(b, "Anna").substr(0, 8) == "Letters ");
    a.received.clear();
    REQUIRE(ask(b, "bob") == "* Here: anna bob\r\n");
    a.wait(100);
    REQUIRE(a.received == "* bob joined\r\n");
    a.received.clear();
    REQUIRE(ask(b, "hi \x1B[2Jall") == "");
    a.wait(100);
    REQUIRE(a.received == "<bob> hi [2Jall\r\n");

    // The radio's user
    const struct netTermTarget target = { "", "", "", NET_TERM_ROOM, 0 };
    struct netTermView view;
    REQUIRE(netTerm_open(&target) == 0);
    netTerm_poll(NetClient::clock());
    netTerm_view(&view);
    REQUIRE(view.open == false);
    a.received.clear();
    a.wait(100);
    netTerm_poll(NetClient::clock());
    REQUIRE(netTerm_say("hello"));
    a.wait(100);
    REQUIRE(a.received == "* (radio) joined\r\n<(radio)> hello\r\n");
    REQUIRE(ask(a, "/who") == "* Here: anna bob (radio)\r\n");
    ask(a, "x");
    ask(b, "/quit");
    REQUIRE(b.closed);
    netTerm_poll(NetClient::clock());
    netTerm_view(&view);
    REQUIRE(std::string(view.text)
            == "* Here: anna bob (radio)\n> hello\n<anna> x\n* bob left\n");
    netTerm_close();

    // Off in the settings
    state.settings.netServices = NET_SERVICES_WEB;
    state.settings.netChat = 0;
    a.wait(100);
    REQUIRE(a.closed);
    REQUIRE(netTerm_open(&target) == -EACCES);
}

TEST_CASE("One chat room for the cable and the air", "[net_talk]")
{
    Talks on(NET_SHELL_OFF, true);
    state.settings.dmr_id = 2308093;
    state.settings.netAir = 1;
    NetClient::links = NET_LINK_USB | NET_LINK_AIR;
    NetClient a(87);
    NetClient b(87, NET_LINK_AIR);

    a.wait(100);
    b.wait(100);
    REQUIRE(ask(a, "anna") == "* Here: anna\r\n");
    REQUIRE(ask(b, "Anna").substr(0, 8) == "Letters ");
    REQUIRE(ask(b, "bob") == "* Here: bob anna\r\n");
    a.received.clear();
    ask(b, "hello");
    REQUIRE(a.received == "<bob> hello\r\n");

    // One network goes, the other stays
    NetClient::links = NET_LINK_USB;
    a.received.clear();
    a.wait(100);
    REQUIRE(ask(a, "/who") == "* Here: anna\r\n");
    REQUIRE_FALSE(a.closed);
}

TEST_CASE("Talk with nonsense", "[net_talk]")
{
    Talks on(NET_SHELL_PLAIN, true);

    srand(8);
    for (int i = 0; i < 300; i++) {
        NetClient c((rand() % 2) ? 23 : 87);
        if (rand() % 2)
            ask(c, (rand() % 2) ? "secret" : "bob", 10);
        std::string data;
        for (int k = rand() % 900; k > 0; k--)
            data += (rand() % 9) ? rand() : "\r\n \xFF"[rand() % 4];
        c.write(data);
        if (rand() % 2)
            c.close();
        c.wait(rand() % 50);
        NetClient::clock() += rand() % 100000;
    }
}

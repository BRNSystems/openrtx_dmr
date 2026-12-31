/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstring>
#include <string>

#include "core/net_console.h"

static std::string shown(const std::string &bytes)
{
    struct netConsole c = {};
    for (const char ch : bytes)
        netConsole_put(&c, ch);
    REQUIRE(strlen(c.text) == c.len);
    return c.text;
}

TEST_CASE("Console shows text only", "[net_console]")
{
    REQUIRE(shown("a\r\nb\tc\x07\x7F") == "a\nb c");
    REQUIRE(shown("\x1B[1;31mred\x1B[0m \x1B]0;title\x07x\x1B"
                  "cy")
            == "red xy");
    REQUIRE(shown("\x1B[12\nnext") == "next");
    REQUIRE(shown("ab\b\bc\n\bd") == "c\nd");
    REQUIRE(shown("\xC5\x99"
                  "e\xE2\x82\xAC")
            == "?e?");
}

TEST_CASE("Console forgets the oldest lines", "[net_console]")
{
    struct netConsole c = {};
    for (int i = 0; i < 500; i++)
        netConsole_line(&c, "line %d", i);
    const std::string text = c.text;
    REQUIRE(text.size() > 800);
    REQUIRE(text.find("line 499\n") == (text.size() - 9));
    REQUIRE(text.find("line ") == 0);

    // One line only, longer than all of it
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < 5000; i++)
        netConsole_put(&c, 'x');
    REQUIRE(strlen(c.text) == c.len);

    memset(&c, 0, sizeof(c));
    netConsole_put(&c, 'a');
    netConsole_line(&c, "%s", "b\x1B[c\nd");
    REQUIRE(std::string(c.text) == "a\nbd\n");
}

struct Telnet {
    struct telnet t = {};
    struct netOutput out = {};
    std::string text;

    void feed(const std::string &bytes)
    {
        for (const char ch : bytes) {
            if (telnet_take(&t, ch, &out))
                text += ch;
        }
    }

    std::string sent() const
    {
        return std::string(out.buf, out.len);
    }
};

TEST_CASE("Telnet options are refused", "[net_console]")
{
    Telnet t;

    // WILL ECHO, DO NAWS, WONT x, DONT x, a subnegotiation, NOP, IAC IAC
    t.feed("a\xFF\xFB\x01"
           "b\xFF\xFD\x1F"
           "c\xFF\xFC\x05\xFF\xFE\x05"
           "d"
           "\xFF\xFA\x18\x01xy\xFF\xFFz\xFF\xF0"
           "e\xFF\xF1"
           "f\xFF\xFFg");
    REQUIRE(t.text == "abcdef\xFFg");
    REQUIRE(t.sent() == "\xFF\xFE\x01\xFF\xFC\x1F");

    // Not without end
    for (int i = 0; i < 1000; i++) {
        t.feed("\xFF\xFB\x01");
        t.out.len = 0;
    }
    t.feed("\xFF\xFD\x01x");
    REQUIRE(t.sent().empty());
    REQUIRE(t.text.back() == 'x');
}

TEST_CASE("Output takes lines whole", "[net_console]")
{
    struct netOutput out = {};
    const std::string text(200, 'x');

    REQUIRE(netOutput_line(&out, "%s", text.c_str()));
    REQUIRE(netOutput_line(&out, "%s", text.c_str()));
    REQUIRE(netOutput_line(&out, "%s", text.c_str()) == false);
    REQUIRE(out.len == 404);
    REQUIRE(netOutput_line(&out, "%s", std::string(500, 'y').c_str()) == false);
    REQUIRE(std::string(out.buf, out.len) == text + "\r\n" + text + "\r\n");
}

TEST_CASE("Console and telnet with nonsense", "[net_console]")
{
    struct netConsole c = {};
    Telnet t;

    srand(6);
    for (int i = 0; i < 300000; i++) {
        const char byte = (rand() % 3) ? rand() :
                                         "\x1B[]\n\xFF\xFB\xFA"[rand() % 7];
        t.out.len = 0;
        if (telnet_take(&t.t, byte, &t.out))
            netConsole_put(&c, byte);
        REQUIRE(c.len < NET_CONSOLE_SIZE);
    }
    REQUIRE(strlen(c.text) == c.len);
}

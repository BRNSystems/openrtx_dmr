/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstring>
#include <string>

#include "core/irc.h"

struct Irc {
    struct irc irc;
    struct netConsole con = {};
    struct netOutput out = {};
    uint32_t now = 1000;

    Irc(const char *nick = "me", const char *channel = "#ham")
    {
        irc_start(&irc, nick, channel, &out);
    }

    /// What is sent for these lines.
    std::string take(const std::string &bytes)
    {
        out.len = 0;
        for (const char ch : bytes)
            irc_take(&irc, ch, now, &con, &out);
        return std::string(out.buf, out.len);
    }

    std::string say(const char *text)
    {
        out.len = 0;
        irc_say(&irc, text, &con, &out);
        return std::string(out.buf, out.len);
    }

    /// What is shown since the last call.
    std::string shown()
    {
        const std::string text = con.text;
        memset(&con, 0, sizeof(con));
        return text;
    }
};

TEST_CASE("IRC registers and joins", "[irc]")
{
    Irc i;
    REQUIRE(std::string(i.out.buf, i.out.len)
            == "NICK me\r\nUSER me 0 * :OpenRTX\r\n");
    REQUIRE(i.take(":s NOTICE * :*** Looking up\r\n") == "");
    REQUIRE(i.shown() == "-s- *** Looking up\n");
    REQUIRE(i.take(":s 433 * me :Nickname is already in use\r\n")
            == "NICK me_\r\n");
    REQUIRE(i.take("PING :abc 1\r\n") == "PONG :abc 1\r\n");
    REQUIRE(i.take(":s 001 me_ :Welcome\r\n:s 372 me_ :- motd\r\n")
            == "JOIN #ham\r\n");
    REQUIRE(i.shown() == "* You are me_\n");
    i.take(":me_!u@h JOIN #ham\r\n:s 332 me_ #ham :The topic\r\n"
           ":s 353 me_ = #ham :me_ @bob\r\n:s 366 me_ #ham :End\r\n");
    REQUIRE(i.shown()
            == "* me_ joined #ham\n* Topic: The topic\n* Here: me_ @bob\n");

    REQUIRE(std::string(Irc("a b:\r\nQUIT", "x y,z").irc.nick) == "a_b___QUIT");
    REQUIRE(std::string(Irc("a", "x y,z").irc.channel) == "#x_y_z");
}

TEST_CASE("IRC shows what others say", "[irc]")
{
    Irc i;

    i.take(":bob!u@h PRIVMSG #ham :hello  there\r\n");
    REQUIRE(i.shown() == "<bob> hello  there\n");
    i.take("@time=1 :bob!u@h PRIVMSG ME :psst\n");
    REQUIRE(i.shown() == "*bob* psst\n");
    i.take(":bob!u@h PRIVMSG #ham :\x01"
           "ACTION waves\x01\r\n");
    REQUIRE(i.shown() == "* bob waves\n");
    REQUIRE(i.take(":bob!u@h PRIVMSG me :\x01VERSION\x01\r\n") == "");
    REQUIRE(i.shown() == "");
    i.take(":bob!u@h PRIVMSG #ham :\x03"
           "04,12red\x03 1,5 \x02"
           "bold\r\n");
    REQUIRE(i.shown() == "<bob> red 1,5 bold\n");
    i.take(":bob!u@h NICK :rob\r\n:me!u@h NICK :mo\r\n:rob!u@h QUIT :bye\r\n"
           ":s 404 mo #ham :Cannot send\r\nERROR :Closing\r\n");
    REQUIRE(i.shown()
            == "* bob is now rob\n* me is now mo\n* rob left\n"
               "! Cannot send\n! Closing\n");
    REQUIRE(std::string(i.irc.nick) == "mo");
}

TEST_CASE("IRC says what is typed", "[irc]")
{
    Irc i;

    REQUIRE(i.say("hi all") == "PRIVMSG #ham :hi all\r\n");
    REQUIRE(i.say("/me waves")
            == "PRIVMSG #ham :\x01"
               "ACTION waves\x01\r\n");
    REQUIRE(i.say("/msg bob a b") == "PRIVMSG bob :a b\r\n");
    REQUIRE(i.shown() == "<me> hi all\n* me waves\nto *bob* a b\n");
    REQUIRE(i.say("/join other") == "PART #ham\r\nJOIN #other\r\n");
    REQUIRE(i.say("/nick x") == "NICK x\r\n");
    REQUIRE(i.say("/quit bye") == "QUIT :bye\r\n");
    REQUIRE(i.say("/msg") == "");
    REQUIRE(i.say("") == "");
    REQUIRE(i.say("/longcommand x") == "");
    REQUIRE(Irc("a", "").say("x") == "");
}

TEST_CASE("IRC answers a ping now and then", "[irc]")
{
    Irc i;
    REQUIRE(i.take("PING x\r\nPING y\r\n") == "PONG :x\r\n");
    i.now += 19000;
    REQUIRE(i.take("PING y\r\n") == "");
    i.now += 1000;
    REQUIRE(i.take("PING y\r\n") == "PONG :y\r\n");
}

TEST_CASE("IRC joins once, whatever the server says", "[irc]")
{
    Irc i;
    REQUIRE(i.take(":s 001 me :Hi\r\n") == "JOIN #ham\r\n");
    REQUIRE(i.take(":s 001 me :Hi\r\n:s 001 me :Hi\r\n") == "");
}

TEST_CASE("IRC with nonsense", "[irc]")
{
    static const char *const words[] = {
        ":",
        " ",
        "a!b@c",
        "PRIVMSG",
        "NOTICE",
        "433",
        "001",
        "332",
        "353",
        "#ham",
        "me",
        "\x01"
        "ACTION ",
        "\x01",
        "\x03",
        "12,",
        "\r\n",
        "\n",
        "NICK",
        "KICK",
        "PING",
        "@",
        "404",
        "TOPIC",
        "x",
        "JOIN",
        "%s%n",
        "0123456789012345678901234567890123456789",
    };
    Irc i;

    srand(7);
    for (int k = 0; k < 400000; k++) {
        i.take(words[rand() % (sizeof(words) / sizeof(*words))]);
        i.now += rand() % 1000;
        REQUIRE(strlen(i.irc.nick) < IRC_NAME_SIZE);
        REQUIRE(i.irc.len < IRC_LINE_SIZE);
    }
}

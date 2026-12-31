/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>

#include "core/net_auth.h"

using Bytes = std::vector<uint8_t>;

static constexpr char PASSWORD[] = "correct horse";
static uint32_t randomValue = 1;

static uint32_t testRandom(void)
{
    return randomValue++ * 2654435761U;
}

static Bytes mac(const Bytes &key, const Bytes &data, const size_t len)
{
    struct hmacSha256 ctx;
    Bytes out(SHA256_BYTES);

    hmacSha256_init(&ctx, key.data(), key.size());
    hmacSha256_update(&ctx, data.data(), data.size());
    hmacSha256_final(&ctx, out.data());
    out.resize(len);
    return out;
}

static Bytes text(const char *s)
{
    return Bytes(s, s + strlen(s));
}

static void add(Bytes &to, const Bytes &more)
{
    to.insert(to.end(), more.begin(), more.end());
}

struct Radio {
    struct netAuthSession s;
    std::string password = PASSWORD;
    std::string readPassword;
    uint32_t now = 0xFFFFFFF0;
    bool taken = false; ///< The last datagram was of the session.
    Bytes payload;

    Radio()
    {
        netAuth_init(&s, testRandom);
    }

    bool isOpen(const char *full)
    {
        const struct netPasswords passwords = { full, readPassword.c_str() };
        return netAuth_open(&s, &passwords, now);
    }

    Bytes input(const Bytes &datagram)
    {
        uint8_t out[NET_AUTH_ANSWER_MAX];
        const uint8_t *data;
        size_t dataLen;
        const struct netPasswords passwords = { password.c_str(),
                                                readPassword.c_str() };
        const size_t len = netAuth_input(&s, &passwords, datagram.data(),
                                         datagram.size(), now, out, &data,
                                         &dataLen);
        REQUIRE(len <= sizeof(out));
        taken = data != nullptr;
        payload = taken ? Bytes(data, data + dataLen) : Bytes();
        return Bytes(out, out + len);
    }
};

/// The PC, made from the specification.
struct Pc {
    Radio &radio;
    Bytes nonce;
    Bytes key;
    uint32_t counter = 0;

    explicit Pc(Radio &r) : radio(r), nonce(16, 0x5A)
    {
    }

    Bytes hello() const
    {
        Bytes d = text("RL\x01");
        add(d, nonce);
        return d;
    }

    /// A login for the challenge.
    Bytes login(const Bytes &challenge, const char *password)
    {
        const Bytes nonces(challenge.begin() + 4, challenge.end());
        Bytes seed = text("OpenRTX host link");
        add(seed, nonces);
        key = mac(text(password), seed, 32);
        Bytes d = text("RL\x03");
        add(d, nonces);
        add(d, mac(key, text("login"), 16));
        return d;
    }

    Bytes data(const Bytes &payload, const uint8_t direction = 0)
    {
        counter++;
        Bytes head;
        for (int i = 0; i < 4; i++)
            head.push_back(counter >> (8 * i));
        Bytes signedPart = { direction };
        add(signedPart, head);
        add(signedPart, payload);
        Bytes d = text("RL\x05");
        add(d, head);
        add(d, mac(key, signedPart, 12));
        add(d, payload);
        return d;
    }

    void connect()
    {
        const Bytes answer = radio.input(login(radio.input(hello()), PASSWORD));
        REQUIRE(answer.size() == 36);
        REQUIRE(answer[2] == NET_AUTH_WELCOME);
        REQUIRE(answer[3] == NET_AUTH_ACCEPTED);
        REQUIRE(Bytes(answer.begin() + 20, answer.end())
                == mac(key, text("welcome"), 16));
        REQUIRE(radio.taken);
        REQUIRE(radio.payload.empty());
        counter = 0;
    }
};

static const Bytes noSession = { 'R', 'L', NET_AUTH_NO_SESSION };

TEST_CASE("Host link session: login and data both ways", "[net_auth]")
{
    Radio radio;
    Pc pc(radio);

    const Bytes challenge = radio.input(pc.hello());
    REQUIRE(challenge.size() == 36);
    REQUIRE(challenge[2] == NET_AUTH_CHALLENGE);
    REQUIRE(challenge[3] == 1);
    REQUIRE(Bytes(challenge.begin() + 4, challenge.begin() + 20) == pc.nonce);
    REQUIRE_FALSE(radio.taken);
    pc.connect();

    REQUIRE(radio.input(pc.data({ 1, 2, 3 })).empty());
    REQUIRE(radio.payload == Bytes{ 1, 2, 3 });
    REQUIRE(radio.input(pc.data({})).empty());
    REQUIRE(radio.taken);

    uint8_t out[NET_AUTH_DATA_OFFSET + 2] = {};
    out[NET_AUTH_DATA_OFFSET] = 7;
    out[NET_AUTH_DATA_OFFSET + 1] = 8;
    REQUIRE(netAuth_seal(&radio.s, out, 2) == sizeof(out));
    pc.counter = 0;
    REQUIRE(Bytes(out, out + sizeof(out)) == pc.data({ 7, 8 }, 1));
}

TEST_CASE("Host link session: what is refused", "[net_auth]")
{
    Radio radio;
    Pc pc(radio);

    SECTION("Data without a session")
    {
        pc.key = Bytes(32, 0);
        REQUIRE(radio.input(pc.data({ 1 })) == noSession);
        REQUIRE_FALSE(radio.taken);
    }
    SECTION("A repeated or older datagram")
    {
        pc.connect();
        const Bytes first = pc.data({ 1 });
        const Bytes second = pc.data({ 2 });
        radio.input(second);
        REQUIRE(radio.taken);
        REQUIRE(radio.input(second).empty());
        REQUIRE_FALSE(radio.taken);
        REQUIRE(radio.input(first).empty());
        REQUIRE_FALSE(radio.taken);
    }
    SECTION("An altered one, at any byte")
    {
        pc.connect();
        const Bytes good = pc.data({ 1, 2, 3 });
        for (size_t i = 0; i < good.size(); i++) {
            Bytes bad = good;
            bad[i] ^= 1;
            radio.input(bad);
            REQUIRE_FALSE(radio.taken);
        }
        for (size_t i = 0; i < good.size(); i++) {
            radio.input(Bytes(good.begin(), good.begin() + i));
            REQUIRE_FALSE(radio.taken);
        }
        radio.input(good);
        REQUIRE(radio.taken);
    }
    SECTION("Our own datagram sent back")
    {
        pc.connect();
        radio.input(pc.data({ 1 }, 1));
        REQUIRE_FALSE(radio.taken);
    }
    SECTION("One of the session before")
    {
        pc.connect();
        const Bytes old = pc.data({ 1 });
        pc.nonce[0]++;
        pc.connect();
        REQUIRE(radio.input(old) == noSession);
        REQUIRE_FALSE(radio.taken);
    }
    SECTION("A login a second time")
    {
        const Bytes login = pc.login(radio.input(pc.hello()), PASSWORD);
        radio.input(login);
        REQUIRE(radio.taken);
        REQUIRE(radio.input(login) == noSession);
        REQUIRE_FALSE(radio.taken);
    }
    SECTION("A login that took too long")
    {
        const Bytes login = pc.login(radio.input(pc.hello()), PASSWORD);
        radio.now += 30000;
        REQUIRE(radio.input(login) == noSession);
    }
    SECTION("A session no one uses, or of another password")
    {
        pc.connect();
        radio.now += 299999;
        radio.input(pc.data({}));
        REQUIRE(radio.taken);
        radio.now += 299999;
        REQUIRE(radio.isOpen(PASSWORD));
        REQUIRE_FALSE(radio.isOpen("correct horsf"));
        REQUIRE_FALSE(radio.isOpen(PASSWORD));
        pc.connect();
        radio.now += 300000;
        REQUIRE(radio.input(pc.data({ 1 })) == noSession);
    }
    SECTION("Anything while no password is set")
    {
        radio.password = "";
        const Bytes challenge = radio.input(pc.hello());
        REQUIRE(challenge[3] == 0);
        REQUIRE(radio.input(pc.login(challenge, "")) == noSession);
        REQUIRE_FALSE(radio.taken);
        REQUIRE_FALSE(radio.isOpen(""));
    }
}

TEST_CASE("Host link session: the password for reading", "[net_auth]")
{
    Radio radio;
    Pc pc(radio);

    const auto loginWith = [&](const char *password) {
        pc.counter = 0;
        return radio.input(pc.login(radio.input(pc.hello()), password))[3];
    };
    // Without one an empty password proves nothing
    REQUIRE(loginWith("") == NET_AUTH_REFUSED);

    radio.readPassword = "only look";
    REQUIRE(loginWith("only look") == NET_AUTH_ACCEPTED);
    REQUIRE(radio.s.readOnly);
    radio.input(pc.data({ 1 }));
    REQUIRE(radio.taken);

    REQUIRE(loginWith(PASSWORD) == NET_AUTH_ACCEPTED);
    REQUIRE_FALSE(radio.s.readOnly);

    // The session ends with its own password, not with the other one
    radio.readPassword = "another";
    REQUIRE(radio.isOpen(PASSWORD));
    REQUIRE(loginWith("another") == NET_AUTH_ACCEPTED);
    REQUIRE(radio.isOpen("changed"));
    radio.readPassword = "";
    REQUIRE_FALSE(radio.isOpen("changed"));
}

TEST_CASE("The password for reading needs the full one", "[net_auth]")
{
    static settings_t s;

    strcpy(s.netReadPassword, "only look");
    REQUIRE(std::string(netAuth_passwords(&s).read).empty());
    strcpy(s.netPassword, PASSWORD);
    REQUIRE(std::string(netAuth_passwords(&s).read) == "only look");
    REQUIRE(std::string(netAuth_passwords(&s).full) == PASSWORD);
}

TEST_CASE("Wrong passwords have to wait", "[net_auth]")
{
    Radio radio;
    Pc pc(radio);
    Pc other(radio);
    pc.connect();

    const auto guess = [&](const char *password) {
        return radio.input(other.login(radio.input(other.hello()), password));
    };
    Bytes answer = guess("wrong");
    REQUIRE(answer[3] == NET_AUTH_REFUSED);
    REQUIRE(answer.size() == 21);
    REQUIRE(answer[20] == 0);
    guess("wrong");
    answer = guess("wrong");
    REQUIRE(answer[3] == NET_AUTH_REFUSED);
    REQUIRE(answer[20] == 1);

    // Not even the right one is looked at
    answer = guess(PASSWORD);
    REQUIRE(answer[3] == NET_AUTH_WAIT);
    // The session open goes on
    radio.input(pc.data({ 1 }));
    REQUIRE(radio.taken);

    for (const uint8_t wait : { 2, 4, 8, 16, 32, 60, 60, 60 }) {
        radio.now += 61000;
        answer = guess("wrong");
        REQUIRE(answer[3] == NET_AUTH_REFUSED);
        REQUIRE(answer[20] == wait);
        radio.input(pc.data({}));
        REQUIRE(radio.taken);
    }
    radio.now += 60000;
    REQUIRE(guess(PASSWORD)[3] == NET_AUTH_ACCEPTED);
    REQUIRE(guess("wrong")[20] == 0);
}

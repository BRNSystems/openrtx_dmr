/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/dns.h"

using Bytes = std::vector<uint8_t>;

static constexpr uint16_t ID = 0x1234;

static Bytes operator+(Bytes a, const Bytes &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

static Bytes header(const uint16_t flags, const uint8_t answers)
{
    return { 0x12,
             0x34,
             (uint8_t)(flags >> 8),
             (uint8_t)flags,
             0,
             1,
             0,
             answers,
             0,
             0,
             0,
             0 };
}

static const Bytes QUESTION = { 7,   'e', 'x', 'a', 'm', 'p', 'l', 'e', 3,
                                'o', 'r', 'g', 0,   0,   1,   0,   1 };

/// A record for the name at offset 12.
static Bytes record(const uint8_t type, const Bytes &data)
{
    return Bytes{ 0xC0, 12, 0, type, 0, 1, 0, 0, 1, 0, 0, (uint8_t)data.size() }
         + data;
}

static int answer(const Bytes &msg, uint32_t &ip)
{
    // In memory of its own size, for the address sanitizer
    return dns_answer(msg.data(), msg.size(), ID, "example.org", &ip);
}

TEST_CASE("DNS question", "[dns]")
{
    uint8_t out[DNS_QUERY_MAX];

    for (const char *name : { "example.org", "example.org." }) {
        const size_t len = dns_query(out, ID, name);
        REQUIRE(Bytes(out, out + len) == header(0x0100, 0) + QUESTION);
    }
    REQUIRE(dns_query(out, ID, std::string(63, 'a').c_str()) == DNS_QUERY_MAX);
    for (const char *bad : { "", ".", "a..b", ".a" })
        REQUIRE(dns_query(out, ID, bad) == 0);
    REQUIRE(dns_query(out, ID, std::string(64, 'a').c_str()) == 0);
}

TEST_CASE("DNS answer", "[dns]")
{
    const Bytes address = record(1, { 93, 184, 215, 14 });
    uint32_t ip = 0;

    SECTION("An address")
    {
        REQUIRE(answer(header(0x8180, 1) + QUESTION + address, ip) == 0);
        REQUIRE(ip == 0x5DB8D70E);
    }
    SECTION("After another name")
    {
        const Bytes other = record(5, { 1, 'x', 0xC0, 12 });
        REQUIRE(answer(header(0x8180, 2) + QUESTION + other + address, ip)
                == 0);
        REQUIRE(ip == 0x5DB8D70E);
        REQUIRE(answer(header(0x8180, 1) + QUESTION + other, ip) == -ENOENT);
    }
    SECTION("Errors of the server")
    {
        REQUIRE(answer(header(0x8183, 0) + QUESTION, ip) == -ENOENT);
        REQUIRE(answer(header(0x8182, 0) + QUESTION, ip) == -EIO);
    }
    SECTION("In another case")
    {
        Bytes msg = header(0x8180, 1) + QUESTION + address;
        msg[13] = 'E';
        REQUIRE(answer(msg, ip) == 0);
    }
    SECTION("Not an answer to this")
    {
        Bytes msg = header(0x8180, 1) + QUESTION + address;
        msg[1] ^= 1;
        REQUIRE(answer(msg, ip) == -EBADMSG);
        msg = header(0x8180, 1) + QUESTION + address;
        msg[14] = 'y';
        REQUIRE(answer(msg, ip) == -EBADMSG);
        REQUIRE(answer(header(0x0100, 1) + QUESTION + address, ip) == -EBADMSG);
        REQUIRE(answer({}, ip) == -EBADMSG);
    }
}

TEST_CASE("DNS answers of nonsense", "[dns]")
{
    const Bytes good = header(0x8180, 3) + QUESTION
                     + record(5, { 1, 'x', 0xC0, 12 })
                     + record(1, { 1, 2, 3, 4 });
    uint32_t ip;

    for (size_t len = 0; len < good.size(); len++)
        REQUIRE(answer(Bytes(good.begin(), good.begin() + len), ip) < 0);

    srand(1);
    for (int i = 0; i < 200000; i++) {
        Bytes msg = good;
        msg.resize(29 + (rand() % (good.size() - 28)));
        for (int k = rand() % 6; k >= 0; k--)
            msg[(rand() % 4) ? (29 + (rand() % (msg.size() - 28))) - 1 :
                               (6 + (rand() % 2))] = rand();
        answer(msg, ip);
    }
}

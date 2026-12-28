/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/m17_address.h"

TEST_CASE("M17 address round trip", "[m17][address]")
{
    uint8_t address[M17_ADDRESS_SIZE];
    char call[M17_ADDRESS_CALL_MAX + 1];

    // Base 40, the first character least significant: 10476881
    const uint8_t example[] = { 0x00, 0x00, 0x00, 0x9F, 0xDD, 0x51 };
    REQUIRE(m17addr_encode("AB1CD", address) == 0);
    REQUIRE(memcmp(address, example, sizeof(example)) == 0);

    for (const char *text : { "A", "OM1ABC", "OM/AB1C-9", "M17-M17 C" }) {
        REQUIRE(m17addr_encode(text, address) == 0);
        REQUIRE(m17addr_decode(address, call) == 0);
        REQUIRE(strcmp(call, text) == 0);
    }

    REQUIRE(m17addr_encode("om1abc", address) == 0);
    REQUIRE(m17addr_decode(address, call) == 0);
    REQUIRE(strcmp(call, "OM1ABC") == 0);

    REQUIRE(m17addr_encode("ALL", address) == 0);
    for (const uint8_t b : address)
        REQUIRE(b == 0xFF);
}

TEST_CASE("M17 address refuses what it cannot encode", "[m17][address]")
{
    uint8_t address[M17_ADDRESS_SIZE] = { 0 };
    char call[M17_ADDRESS_CALL_MAX + 1] = "X";

    for (const char *text :
         { "", " ", " AB", "AB ", "AB1CDEFGHI", "AB_1", "INVALID" })
        REQUIRE(m17addr_encode(text, address) == -EINVAL);

    REQUIRE(m17addr_decode(address, call) == -EINVAL);
    REQUIRE(call[0] == '\0');
}

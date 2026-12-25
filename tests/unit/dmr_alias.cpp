/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>

#include "protocols/data/dmr_alias.h"

/*
 * Talker alias LCs, docs/specs/dmr-extras.md 2. There is no captured vector
 * in the tree: the layout is that of the specification text, and the 7-bit
 * vectors below are packed by hand from it.
 */

static std::string feed(struct dmrAliasRx *rx,
                        const uint8_t (*lc)[DMR_LC_BYTES], const size_t count)
{
    for (size_t i = 0; i < count; i++)
        dmrAlias_rxLc(rx, lc[i]);

    return rx->text;
}

TEST_CASE("Talker alias 8-bit encode and decode", "[dmr][alias]")
{
    uint8_t lc[DMR_ALIAS_BLOCKS][DMR_LC_BYTES];
    struct dmrAliasRx rx;

    SECTION("a callsign fits the header")
    {
        REQUIRE(dmrAlias_encode("OK1ABC", lc) == 1);
        REQUIRE(lc[0][0] == 4);
        REQUIRE(lc[0][1] == 0);
        // Format 1 in bits 7-6, length 6 in bits 5-1
        REQUIRE(lc[0][2] == ((1 << 6) | (6 << 1)));
        REQUIRE(memcmp(&lc[0][3], "OK1ABC", 6) == 0);

        dmrAlias_reset(&rx);
        REQUIRE(feed(&rx, lc, 1) == "OK1ABC");
        REQUIRE(rx.complete);
    }

    SECTION("a long text takes the blocks")
    {
        const char *text = "RadioFoundry bench modem";

        REQUIRE(dmrAlias_encode(text, lc) == 4);
        for (size_t i = 0; i < 4; i++)
            REQUIRE(lc[i][0] == 4 + i);

        dmrAlias_reset(&rx);
        REQUIRE(feed(&rx, lc, 4) == text);
        REQUIRE(rx.complete);
    }

    SECTION("a text longer than the format holds is cut")
    {
        std::string text(40, 'A');

        REQUIRE(dmrAlias_encode(text.c_str(), lc) == 4);
        dmrAlias_reset(&rx);
        REQUIRE(feed(&rx, lc, 4) == std::string(DMR_ALIAS_ISO8_MAX, 'A'));
    }

    SECTION("an empty text sends nothing")
    {
        REQUIRE(dmrAlias_encode("", lc) == 0);
    }
}

TEST_CASE("Talker alias blocks arrive in any order", "[dmr][alias]")
{
    uint8_t lc[DMR_ALIAS_BLOCKS][DMR_LC_BYTES];
    struct dmrAliasRx rx;
    const char *text = "Bruno OK1ABC testing";

    REQUIRE(dmrAlias_encode(text, lc) == 3);
    dmrAlias_reset(&rx);

    // Block 2 and 1 first, the header last
    dmrAlias_rxLc(&rx, lc[2]);
    dmrAlias_rxLc(&rx, lc[1]);
    REQUIRE(rx.complete == false);
    REQUIRE(dmrAlias_rxLc(&rx, lc[0]));
    REQUIRE(std::string(rx.text) == text);
    REQUIRE(rx.complete);
}

TEST_CASE("Talker alias partial text and restart", "[dmr][alias]")
{
    uint8_t lc[DMR_ALIAS_BLOCKS][DMR_LC_BYTES];
    struct dmrAliasRx rx;

    REQUIRE(dmrAlias_encode("Bruno OK1ABC testing", lc) == 3);
    dmrAlias_reset(&rx);

    // The header alone shows what it has
    REQUIRE(feed(&rx, lc, 1) == "Bruno ");
    REQUIRE(rx.complete == false);

    // The same header again changes nothing
    REQUIRE(dmrAlias_rxLc(&rx, lc[0]) == false);

    // Another header starts a new alias
    uint8_t other[DMR_ALIAS_BLOCKS][DMR_LC_BYTES];
    REQUIRE(dmrAlias_encode("N0CALL", other) == 1);
    REQUIRE(feed(&rx, other, 1) == "N0CALL");
    REQUIRE(rx.complete);
}

TEST_CASE("Talker alias 7-bit text", "[dmr][alias]")
{
    struct dmrAliasRx rx;

    /*
     * "AB" in 7 bits: 'A' 1000001, 'B' 1000010. The first bit is the last
     * bit of octet 2 of the LC, then octets 3 to 8 whole:
     * bit stream 1000001 1000010 -> octet 2 ends in 1, octet 3 = 0000011,
     * then 000010 in the top of octet 4... so octet 3 = 0b00000110,
     * octet 4 = 0b00010000.
     */
    uint8_t lc[DMR_LC_BYTES] = { 4, 0, 0, 0, 0, 0, 0, 0, 0 };
    lc[2] = (0 << 6) | (2 << 1) | 1; // 7-bit, length 2, first bit 1
    lc[3] = 0x06;                    // 0000 011 | 0
    lc[4] = 0x10;                    // 0001 0000

    dmrAlias_reset(&rx);
    REQUIRE(dmrAlias_rxLc(&rx, lc));
    REQUIRE(std::string(rx.text) == "AB");
    REQUIRE(rx.complete);
}

TEST_CASE("Talker alias UTF-8 and UTF-16 text", "[dmr][alias]")
{
    struct dmrAliasRx rx;
    uint8_t lc[DMR_LC_BYTES] = { 4, 0, 0, 0, 0, 0, 0, 0, 0 };

    SECTION("UTF-8: a multi-byte sequence is one unknown character")
    {
        // "A", e acute (C3 A9), "B"
        lc[2] = (2 << 6) | (3 << 1);
        lc[3] = 'A';
        lc[4] = 0xC3;
        lc[5] = 0xA9;
        lc[6] = 'B';

        dmrAlias_reset(&rx);
        dmrAlias_rxLc(&rx, lc);
        REQUIRE(std::string(rx.text) == "A?B");
    }

    SECTION("UTF-16 big endian")
    {
        lc[2] = (3 << 6) | (3 << 1);
        lc[3] = 0x00;
        lc[4] = 'H';
        lc[5] = 0x00;
        lc[6] = 'i';
        lc[7] = 0x20;
        lc[8] = 0xAC; // Euro sign

        dmrAlias_reset(&rx);
        dmrAlias_rxLc(&rx, lc);
        REQUIRE(std::string(rx.text) == "Hi?");
    }
}

TEST_CASE("Talker alias LC recognition", "[dmr][alias]")
{
    uint8_t lc[DMR_LC_BYTES] = { 0 };

    for (uint8_t flco = 0; flco < 16; flco++) {
        lc[0] = flco;
        REQUIRE(dmrAlias_isLc(lc) == ((flco >= 4) && (flco <= 7)));
    }

    // Another feature set is not the standard alias
    lc[0] = 4;
    lc[1] = 0x10;
    REQUIRE(dmrAlias_isLc(lc) == false);

    // The reserved and protect flag bits do not change the opcode
    lc[1] = 0;
    lc[0] = 0x80 | 5;
    REQUIRE(dmrAlias_isLc(lc));

    struct dmrAliasRx rx;
    dmrAlias_reset(&rx);
    lc[0] = 0; // A voice LC
    REQUIRE(dmrAlias_rxLc(&rx, lc) == false);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

#include "protocols/data/aprs.h"

TEST_CASE("APRS formats uncompressed position and hemispheres", "[aprs]")
{
    char information[APRS_POSITION_MAX_LENGTH + 1U];

    REQUIRE(aprs_format_position(37774900, -122419400, '/', '>', "OPENRTX",
                                 information, sizeof(information)));
    REQUIRE(std::strcmp(information, "!3746.49N/12225.16W>OPENRTX") == 0);
}

TEST_CASE("APRS rounds minute rollover and rejects invalid positions", "[aprs]")
{
    char information[APRS_POSITION_MAX_LENGTH + 1U];

    const bool encoded = aprs_format_position(12999999, 179999999, '\\', '>', "",
                                              information, sizeof(information));
    REQUIRE(encoded);
    REQUIRE(std::strcmp(information, "!1300.00N\\18000.00E>") == 0);
    REQUIRE_FALSE(aprs_format_position(90000001, 0, '/', '>', "", information,
                                       sizeof(information)));
    REQUIRE_FALSE(aprs_format_position(0, 0, '/', '>', "", information, 2U));
}

TEST_CASE("APRS position report encodes as an AX.25 UI frame", "[aprs][ax25]")
{
    const struct ax25_address source = {{"N0CALL"}, 7U};
    uint8_t frame[128] = {};
    size_t bits = 0U;

    REQUIRE(aprs_encode_position_frame(&source, 37774900, -122419400,
                                       '/', '>', "OPENRTX", frame,
                                       sizeof(frame), &bits));
    REQUIRE(bits > 128U);
    REQUIRE((frame[0] & 0xFFU) == 0x7EU);
}

TEST_CASE("APRS directed messages format and round-trip in AX.25", "[aprs]")
{
    const struct ax25_address source = {{"N0CALL"}, 7U};
    uint8_t frame[256] = {};
    size_t frameBits = 0U;

    REQUIRE(aprs_encode_message_frame(&source, "K1ABC", "Meet at the hill",
                                      frame, sizeof(frame), &frameBits));
    char formatted[APRS_MESSAGE_MAX_LENGTH + 16U] = {};
    REQUIRE(aprs_format_message("K1ABC", "Meet at the hill", formatted,
                                sizeof(formatted)));

    struct ax25_address destination = {};
    struct ax25_address decodedSource = {};
    uint8_t information[128] = {};
    size_t informationLength = 0U;
    REQUIRE(ax25_decode_ui(frame, sizeof(frame), frameBits, &destination,
                           &decodedSource, information, sizeof(information),
                           &informationLength));
    REQUIRE(std::string(destination.callsign) == "APRS");
    REQUIRE(std::string(decodedSource.callsign) == "N0CALL");

    char addressee[10] = {};
    char text[APRS_MESSAGE_MAX_LENGTH + 1U] = {};
    size_t textLength = 0U;
    REQUIRE(aprs_decode_message(information, informationLength, addressee,
                                sizeof(addressee), text, sizeof(text),
                                &textLength));
    REQUIRE(std::string(addressee) == "K1ABC");
    REQUIRE(std::string(text, textLength) == "Meet at the hill");
    REQUIRE_FALSE(aprs_format_message("K1/ABC", "hi", text, sizeof(text)));
}
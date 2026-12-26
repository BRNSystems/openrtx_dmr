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

    const bool encoded = aprs_format_position(
        12999999, 179999999, '\\', '>', "", information, sizeof(information));
    REQUIRE(encoded);
    REQUIRE(std::strcmp(information, "!1300.00N\\18000.00E>") == 0);
    REQUIRE_FALSE(aprs_format_position(90000001, 0, '/', '>', "", information,
                                       sizeof(information)));
    REQUIRE_FALSE(aprs_format_position(0, 0, '/', '>', "", information, 2U));
}

TEST_CASE("APRS position report encodes as an AX.25 UI frame", "[aprs][ax25]")
{
    const struct ax25_address source = { { "N0CALL" }, 7U, false };
    uint8_t frame[128] = {};
    size_t bits = 0U;

    REQUIRE(aprs_encode_position_frame(&source, 37774900, -122419400, '/', '>',
                                       "OPENRTX", frame, sizeof(frame), &bits));
    REQUIRE(bits > 128U);
    REQUIRE((frame[0] & 0xFFU) == 0x7EU);
}

TEST_CASE("APRS directed messages format and round-trip in AX.25", "[aprs]")
{
    const struct ax25_address source = { { "N0CALL" }, 7U, false };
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
                           &decodedSource, nullptr, information,
                           sizeof(information), &informationLength));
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
static constexpr int32_t COMPRESSED_TOLERANCE = 10; ///< Microdegrees.

static bool decodePosition(const char *information, int32_t *latitude,
                           int32_t *longitude, std::string *comment)
{
    const uint8_t *text = nullptr;
    size_t textLength = 0U;
    if (aprs_decode_position((const uint8_t *)information,
                             std::strlen(information), latitude, longitude,
                             &text, &textLength)
        != 0)
        return false;

    comment->assign((const char *)text, textLength);
    return true;
}

TEST_CASE("APRS decodes uncompressed and timestamped positions", "[aprs]")
{
    char information[APRS_POSITION_MAX_LENGTH + 1U];
    int32_t latitude = 0;
    int32_t longitude = 0;
    std::string comment;

    REQUIRE(aprs_format_position(37774900, -122419400, '/', '>', "OPENRTX",
                                 information, sizeof(information)));
    REQUIRE(decodePosition(information, &latitude, &longitude, &comment));
    REQUIRE(latitude == 37774833);
    REQUIRE(longitude == -122419333);
    REQUIRE(comment == "OPENRTX");

    REQUIRE(decodePosition("@092345z4903.50S/07201.75E-Home", &latitude,
                           &longitude, &comment));
    REQUIRE(latitude == -49058333);
    REQUIRE(longitude == 72029166);
    REQUIRE(comment == "Home");

    // Position ambiguity: the last digits are spaces
    REQUIRE(decodePosition("!4903.  N/07201.  W-", &latitude, &longitude,
                           &comment));
    REQUIRE(latitude == 49050000);
    REQUIRE(comment.empty());
}

TEST_CASE("APRS decodes compressed positions", "[aprs]")
{
    int32_t latitude = 0;
    int32_t longitude = 0;
    std::string comment;

    // Example of chapter 9 of the APRS 1.0.1 reference: 49 30N, 72 45W
    REQUIRE(decodePosition("=/5L!!<*e7>7P[x", &latitude, &longitude, &comment));
    REQUIRE(latitude == 49500000);
    REQUIRE(std::abs(longitude + 72750000) < COMPRESSED_TOLERANCE);
    REQUIRE(comment == "x");
}

TEST_CASE("APRS rejects fields without a position", "[aprs]")
{
    int32_t latitude = 0;
    int32_t longitude = 0;
    std::string comment;

    REQUIRE_FALSE(
        decodePosition(":N0CALL   :hi", &latitude, &longitude, &comment));
    REQUIRE_FALSE(decodePosition("!4903.50X/07201.75W-", &latitude, &longitude,
                                 &comment));
    REQUIRE_FALSE(decodePosition("!49", &latitude, &longitude, &comment));

    const uint8_t status[] = { '>', 'O', 'K' };
    const uint8_t *text = nullptr;
    size_t textLength = 0U;
    REQUIRE(aprs_decode_status(status, sizeof(status), &text, &textLength)
            == 0);
    REQUIRE(textLength == 2U);
}

/*
 * Mic-E vectors built by hand from APRS 1.0.1 chapter 10.
 * 49 03.50 N, 072 12.75 W, 20 kn, course 251, En Route (bits 110),
 * Kenwood type byte, altitude 120 m, text "hi".
 */
// clang-format off: the fixed fields, then the status text
static const uint8_t MICE_NW[] = {
    '`', 'd', '(', 'g', 0x1e, 0x1e, 'O', '>', '/',
    ']', '"', '5', '4', '}', 'h', 'i',
};

/* 33 25.64 S, 005 30.10 E (longitude offset on, 190-199 range), Emergency */
static const uint8_t MICE_SE[] = {
    '`', '{', ':', '&', 0x1c, 0x1c, 0x1c, '[', '/',
};
// clang-format on

TEST_CASE("APRS Mic-E decodes position, speed, course and altitude",
          "[aprs][mice]")
{
    struct aprs_mice r;

    REQUIRE(aprs_decode_mice("TY0S5P", MICE_NW, sizeof(MICE_NW), &r) == 0);
    REQUIRE(r.latitude == 49058333);
    REQUIRE(r.longitude == -72212500);
    REQUIRE(r.speed == 20);
    REQUIRE(r.course == 251);
    REQUIRE(r.symbol == '>');
    REQUIRE(r.symbol_table == '/');
    REQUIRE(r.has_altitude);
    REQUIRE(r.altitude == 120);
    REQUIRE(r.comment_length == 2);
    REQUIRE(memcmp(r.comment, "hi", 2) == 0);
    REQUIRE(r.message == APRS_MICE_STANDARD);
    REQUIRE(std::string(aprs_mice_message_name(&r)) == "En Route");

    REQUIRE(aprs_decode_mice("3325V4", MICE_SE, sizeof(MICE_SE), &r) == 0);
    REQUIRE(r.latitude == -33427333);
    REQUIRE(r.longitude == 5501666);
    REQUIRE(r.speed == 0);
    REQUIRE(r.course == 0);
    REQUIRE_FALSE(r.has_altitude);
    REQUIRE(r.comment_length == 0);
    REQUIRE(std::string(aprs_mice_message_name(&r)) == "Emergency");
}

TEST_CASE("APRS Mic-E message bits and invalid frames", "[aprs][mice]")
{
    struct aprs_mice r;

    // Custom bits: A-K in the first three characters, 'A' + digit
    REQUIRE(aprs_decode_mice("EJ0S5P", MICE_NW, sizeof(MICE_NW), &r) == 0);
    REQUIRE(r.message == APRS_MICE_CUSTOM);
    REQUIRE(std::string(aprs_mice_message_name(&r)) == "Custom-1");

    // Standard and custom bits mixed
    REQUIRE(aprs_decode_mice("TJ0S5P", MICE_NW, sizeof(MICE_NW), &r) == 0);
    REQUIRE(std::string(aprs_mice_message_name(&r)) == "Unknown");

    // Short destination, bad characters, wrong data type, short field
    REQUIRE(aprs_decode_mice("TY0S5", MICE_NW, sizeof(MICE_NW), &r) == -EINVAL);
    REQUIRE(aprs_decode_mice("TY0M5P", MICE_NW, sizeof(MICE_NW), &r)
            == -EINVAL);
    const uint8_t notMice[] = { '!', 'd', '(', 'g', 0x1e, 0x1e, 'O', '>', '/' };
    REQUIRE(aprs_decode_mice("TY0S5P", notMice, sizeof(notMice), &r)
            == -EINVAL);
    REQUIRE(aprs_decode_mice("TY0S5P", MICE_NW, 8, &r) == -EINVAL);

    // Speed and course past their wrap points
    const uint8_t wrap[] = { '`', 'd', '(', 'g', 108, 30, 28, '>', '/' };
    REQUIRE(aprs_decode_mice("TY0S5P", wrap, sizeof(wrap), &r) == 0);
    REQUIRE(r.speed == 0);    // 80 * 10 + 0 - 800
    REQUIRE(r.course == 200); // 2 * 100 + 0
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "protocols/data/ax25.h"

TEST_CASE("AX.25 UI frame adds flags, addresses, payload, and FCS", "[ax25]")
{
    const struct ax25_address destination = {{"APRS"}, 0U};
    const struct ax25_address source = {{"N0CALL"}, 7U};
    const uint8_t information[] = {'!', '>'};
    uint8_t frame[128] = {};
    size_t bits = 0U;

    REQUIRE(ax25_encode_ui(&destination, &source, nullptr, 0U, information,
                           sizeof(information), frame, sizeof(frame), &bits));
    REQUIRE(bits >= 8U * (2U + 16U + sizeof(information) + 2U));
    REQUIRE((frame[0] & 0xFFU) == 0x7EU);
    uint8_t closingFlag = 0U;
    for (uint8_t bit = 0; bit < 8U; bit++) {
        const size_t position = bits - 8U + bit;
        closingFlag |= (uint8_t)(((frame[position >> 3] >>
                                   (position & 7U)) & 1U) << bit);
    }
    REQUIRE(closingFlag == 0x7EU);

    struct ax25_address decodedDestination = {};
    struct ax25_address decodedSource = {};
    uint8_t decodedInformation[8] = {};
    size_t decodedLength = 0U;
    REQUIRE(ax25_decode_ui(frame, sizeof(frame), bits, &decodedDestination,
                           &decodedSource, decodedInformation,
                           sizeof(decodedInformation), &decodedLength));
    REQUIRE(std::strcmp(decodedDestination.callsign, "APRS") == 0);
    REQUIRE(decodedDestination.ssid == 0U);
    REQUIRE(std::strcmp(decodedSource.callsign, "N0CALL") == 0);
    REQUIRE(decodedSource.ssid == 7U);
    REQUIRE(decodedLength == sizeof(information));
    REQUIRE(std::memcmp(decodedInformation, information,
                        sizeof(information)) == 0);

    frame[(bits - 16U) >> 3] ^= 0x01U;
    REQUIRE_FALSE(ax25_decode_ui(frame, sizeof(frame), bits,
                                 &decodedDestination, &decodedSource,
                                 decodedInformation,
                                 sizeof(decodedInformation), &decodedLength));
}

TEST_CASE("AX.25 rejects malformed callsigns and oversized paths", "[ax25]")
{
    const struct ax25_address destination = {{"APRS"}, 0U};
    const struct ax25_address source = {{"BAD!"}, 0U};
    const uint8_t information[] = {'x'};
    uint8_t frame[32] = {};
    size_t bits = 0U;

    REQUIRE_FALSE(ax25_encode_ui(&destination, &source, nullptr, 0U,
                                 information, sizeof(information), frame,
                                 sizeof(frame), &bits));
    REQUIRE_FALSE(ax25_encode_ui(&destination, &destination, nullptr,
                                 AX25_MAX_PATH + 1U, information,
                                 sizeof(information), frame, sizeof(frame),
                                 &bits));
}
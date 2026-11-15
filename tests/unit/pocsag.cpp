/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "protocols/data/pocsag.h"

TEST_CASE("POCSAG encodes and decodes an alphanumeric page", "[pocsag]")
{
    constexpr uint32_t capcode = 123456U;
    const char message[] = "OPENRTX TEST";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0;
    uint32_t sender = 0;
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U];

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    REQUIRE(frameSize == sizeof(frame));
    REQUIRE(pocsag_decode(frame, frameSize, capcode, &sender, decoded,
                          sizeof(decoded)));
    REQUIRE(sender == capcode);
    REQUIRE(std::strcmp(decoded, message) == 0);
}

TEST_CASE("POCSAG accepts either signal polarity", "[pocsag]")
{
    constexpr uint32_t capcode = 765432U;
    const char message[] = "INVERTED";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0;
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U];

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    for (size_t i = 0; i < frameSize; i++)
        frame[i] = static_cast<uint8_t>(~frame[i]);

    REQUIRE(pocsag_decode(frame, frameSize, capcode, nullptr, decoded,
                          sizeof(decoded)));
    REQUIRE(std::strcmp(decoded, message) == 0);
}

TEST_CASE("POCSAG rejects invalid input and undersized output", "[pocsag]")
{
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 99U;

    REQUIRE_FALSE(pocsag_encode(POCSAG_MAX_RIC + 1U, "TEST", frame,
                                sizeof(frame), &frameSize));
    REQUIRE(frameSize == 0U);
    REQUIRE_FALSE(pocsag_encode(1U, "TEST", frame, sizeof(frame) - 1U,
                                &frameSize));
    REQUIRE_FALSE(pocsag_encode(1U, "", frame, sizeof(frame), &frameSize));
}
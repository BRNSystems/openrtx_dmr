/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include "protocols/data/ax25.h"

TEST_CASE("AX.25 AFSK modulator preserves 1200-baud duration", "[ax25][afsk]")
{
    const uint8_t frame[] = {0xFFU, 0x00U};
    struct ax25_modulator modulator;
    std::vector<int16_t> samples(640U);

    REQUIRE(ax25_modulator_init(&modulator, frame, sizeof(frame), 16U,
                                48000U, 12000U));
        REQUIRE(ax25_modulator_generate(&modulator, samples.data(), samples.size()) ==
            640U);
    REQUIRE(ax25_modulator_generate(&modulator, samples.data(), 1U) == 0U);
}

TEST_CASE("AX.25 AFSK modulator rejects an undersized frame buffer", "[ax25][afsk]")
{
    const uint8_t frame[] = {0x00U};
    struct ax25_modulator modulator;

    REQUIRE_FALSE(ax25_modulator_init(&modulator, frame, sizeof(frame), 9U,
                                     48000U, 12000U));
}

TEST_CASE("AX.25 AFSK receiver finds arbitrary sample phase", "[ax25][afsk]")
{
    const struct ax25_address destination = {{"APRS"}, 0U};
    const struct ax25_address source = {{"N0CALL"}, 7U};
    const uint8_t information[] = {'!', '>'};
    uint8_t frame[128] = {};
    size_t frameBits = 0U;

    REQUIRE(ax25_encode_ui(&destination, &source, nullptr, 0U, information,
                           sizeof(information), frame, sizeof(frame),
                           &frameBits));

    std::vector<int16_t> samples(7U, 0);
    samples.resize(samples.size() + frameBits * 20U);
    struct ax25_modulator modulator;
    REQUIRE(ax25_modulator_init(&modulator, frame, sizeof(frame), frameBits,
                                24000U, 10000U));
    REQUIRE(ax25_modulator_generate(&modulator, samples.data() + 7U,
                                    frameBits * 20U) == frameBits * 20U);

    struct ax25_afsk_decoder decoder;
    REQUIRE(ax25_afsk_decoder_init(&decoder, 24000U));
    struct ax25_address decodedDestination = {};
    struct ax25_address decodedSource = {};
    uint8_t decodedInformation[16] = {};
    size_t decodedLength = 0U;
    bool found = false;
    for (size_t offset = 0U; offset < samples.size(); offset += 480U) {
        const size_t count = std::min((size_t)480U, samples.size() - offset);
        if (ax25_afsk_decoder_process(&decoder, samples.data() + offset,
                                      count, &decodedDestination,
                                      &decodedSource, decodedInformation,
                                      sizeof(decodedInformation),
                                      &decodedLength)) {
            found = true;
            break;
        }
    }

    REQUIRE(found);
    REQUIRE(std::string(decodedDestination.callsign) == "APRS");
    REQUIRE(std::string(decodedSource.callsign) == "N0CALL");
    REQUIRE(decodedSource.ssid == 7U);
    REQUIRE(decodedLength == sizeof(information));
    REQUIRE(std::equal(std::begin(information), std::end(information),
                       decodedInformation));
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/rtty.h"

#include <vector>

TEST_CASE("RTTY streams standard ITA2 frame durations", "[rtty]")
{
    struct rtty_encoder encoder;
    const char message[] = "E";
    int16_t samples[256];
    size_t sample_count = 0U;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U,
                              48000U, 45450U, 2125U, 2295U, 12000U));
    for (;;) {
        const size_t generated = rtty_generate_samples(&encoder, samples,
                                                       sizeof(samples) /
                                                           sizeof(samples[0]));
        if (generated == 0U)
            break;
        sample_count += generated;
    }

    REQUIRE(sample_count == 10034U);
    REQUIRE(rtty_generate_samples(&encoder, samples, 1U) == 0U);
}

TEST_CASE("RTTY inserts a figures shift before digits", "[rtty]")
{
    struct rtty_encoder encoder;
    const char message[] = "A1";
    int16_t samples[512];
    size_t sample_count = 0U;
    bool has_audio = false;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U,
                              48000U, 45450U, 2125U, 2295U, 12000U));
    for (;;) {
        const size_t generated = rtty_generate_samples(&encoder, samples,
                                                       sizeof(samples) /
                                                           sizeof(samples[0]));
        if (generated == 0U)
            break;
        sample_count += generated;
        for (size_t i = 0; i < generated; i++)
            has_audio = has_audio || samples[i] != 0;
    }

    REQUIRE(sample_count == 25875U);
    REQUIRE(has_audio);
}

TEST_CASE("RTTY rejects unsupported text and invalid tone settings", "[rtty]")
{
    struct rtty_encoder encoder;
    const char invalid[] = "BAD@TEXT";

    REQUIRE_FALSE(rtty_encoder_init(&encoder, invalid, sizeof(invalid) - 1U,
                                    48000U, 45450U, 2125U, 2295U, 12000U));
    REQUIRE_FALSE(rtty_encoder_init(&encoder, "OK", 2U, 48000U, 45450U,
                                    2125U, 2125U, 12000U));
}

TEST_CASE("RTTY decoder recovers text from generated AFSK samples", "[rtty]")
{
    struct rtty_encoder encoder;
    struct rtty_decoder decoder;
    const char message[] = "E3";
    std::vector<int16_t> samples(40000U);
    char decoded[8] = {};
    size_t sample_count = 0U;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U,
                              48000U, 45450U, 2125U, 2295U, 12000U));
    while (sample_count < samples.size()) {
        const size_t generated = rtty_generate_samples(
            &encoder, samples.data() + sample_count,
            samples.size() - sample_count);
        if (generated == 0U)
            break;
        sample_count += generated;
    }

    REQUIRE(rtty_decoder_init(&decoder, 48000U, 45450U, 2125U, 2295U));
    const size_t decoded_count = rtty_decode_samples(
        &decoder, samples.data(), sample_count, decoded, sizeof(decoded));
    REQUIRE(decoded_count == 2U);
    REQUIRE(decoded[0] == 'E');
    REQUIRE(decoded[1] == '3');
}
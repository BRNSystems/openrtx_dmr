/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "core/interpolator.hpp"
#include "protocols/data/rtty.h"

/*
 * Model of the stock radio's receive audio: the FM voice path de-emphasis,
 * first order with the usual 750 us time constant (a model, not measured on
 * the HR_C6000), at the 8 kHz I2S rate.
 */
static constexpr float DEEMPHASIS_TAU_S = 750e-6f;
static constexpr float I2S_RATE_HZ = 8000.0f;

static std::vector<int16_t> deemphasiseAndUpsample(const int16_t *input,
                                                   const size_t count)
{
    const float alpha = 1.0f
                      - std::exp(-1.0f / (I2S_RATE_HZ * DEEMPHASIS_TAU_S));
    Interpolator<3, 36> upsample(INTERP_8K_24K_TAPS);
    std::vector<int16_t> output(count * 3U);
    float state = 0.0f;

    for (size_t i = 0; i < count; i++) {
        state += alpha * ((float)input[i] - state);
        upsample((int16_t)state, &output[i * 3U]);
    }

    return output;
}

TEST_CASE("RTTY streams standard ITA2 frame durations", "[rtty]")
{
    struct rtty_encoder encoder;
    const char message[] = "E";
    int16_t samples[256];
    size_t sample_count = 0U;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U, 48000U,
                              45450U, 2125U, 2295U, 12000U));
    for (;;) {
        const size_t generated = rtty_generate_samples(
            &encoder, samples, sizeof(samples) / sizeof(samples[0]));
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

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U, 48000U,
                              45450U, 2125U, 2295U, 12000U));
    for (;;) {
        const size_t generated = rtty_generate_samples(
            &encoder, samples, sizeof(samples) / sizeof(samples[0]));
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
    REQUIRE_FALSE(rtty_encoder_init(&encoder, "OK", 2U, 48000U, 45450U, 2125U,
                                    2125U, 12000U));
}

TEST_CASE("RTTY decoder recovers text from generated AFSK samples", "[rtty]")
{
    struct rtty_encoder encoder;
    struct rtty_decoder decoder;
    const char message[] = "E3";
    std::vector<int16_t> samples(40000U);
    char decoded[8] = {};
    size_t sample_count = 0U;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U, 48000U,
                              45450U, 2125U, 2295U, 12000U));
    while (sample_count < samples.size()) {
        const size_t generated =
            rtty_generate_samples(&encoder, samples.data() + sample_count,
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
TEST_CASE("RTTY decoder takes unsigned ADC samples", "[rtty]")
{
    struct rtty_encoder encoder;
    struct rtty_decoder decoder;
    const char message[] = "E3";
    char decoded[8] = {};

    // A 12-bit ADC without the DC removed, at the radio's 24 kHz: mid-scale
    // 2048, +-300 of audio, the receiver open for 100 ms first
    const size_t lead = 2400U;
    std::vector<int16_t> samples(lead + 20000U, 0);
    size_t sample_count = lead;
    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U, 24000U,
                              45450U, 2125U, 2295U, 300U));
    while (sample_count < samples.size()) {
        const size_t generated =
            rtty_generate_samples(&encoder, samples.data() + sample_count,
                                  samples.size() - sample_count);
        if (generated == 0U)
            break;
        sample_count += generated;
    }
    for (int16_t &sample : samples)
        sample = (int16_t)(sample + 2048);

    REQUIRE(rtty_decoder_init(&decoder, 24000U, 45450U, 2125U, 2295U));
    const size_t decoded_count = rtty_decode_samples(
        &decoder, samples.data(), sample_count, decoded, sizeof(decoded));
    REQUIRE(decoded_count == 2U);
    REQUIRE(decoded[0] == 'E');
    REQUIRE(decoded[1] == '3');
}

TEST_CASE("RTTY decoder recovers text from de-emphasised 8 kHz audio upsampled",
          "[rtty]")
{
    struct rtty_encoder encoder;
    struct rtty_decoder decoder;
    const char message[] = "RY73";
    std::vector<int16_t> narrow(16000U);
    char decoded[8] = {};
    size_t sample_count = 0U;

    REQUIRE(rtty_encoder_init(&encoder, message, sizeof(message) - 1U, 8000U,
                              45450U, 2125U, 2295U, 20000U));
    while (sample_count < narrow.size()) {
        const size_t generated =
            rtty_generate_samples(&encoder, narrow.data() + sample_count,
                                  narrow.size() - sample_count);
        if (generated == 0U)
            break;
        sample_count += generated;
    }

    const std::vector<int16_t> samples = deemphasiseAndUpsample(narrow.data(),
                                                                sample_count);

    REQUIRE(rtty_decoder_init(&decoder, 24000U, 45450U, 2125U, 2295U));
    const size_t decoded_count = rtty_decode_samples(
        &decoder, samples.data(), samples.size(), decoded, sizeof(decoded));
    REQUIRE(decoded_count == 4U);
    REQUIRE(decoded[0] == 'R');
    REQUIRE(decoded[1] == 'Y');
    REQUIRE(decoded[2] == '7');
    REQUIRE(decoded[3] == '3');
}

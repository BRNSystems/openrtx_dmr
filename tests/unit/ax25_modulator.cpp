/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/interpolator.hpp"
#include "protocols/data/ax25.h"

/*
 * Model of the stock radio's receive audio: the FM voice path de-emphasis,
 * first order with the usual 750 us time constant (a model, not measured on
 * the HR_C6000), at the 8 kHz I2S rate.
 */
static constexpr float DEEMPHASIS_TAU_S = 750e-6f;
static constexpr float I2S_RATE_HZ = 8000.0f;

static std::vector<int16_t>
deemphasiseAndUpsample(const std::vector<int16_t> &input)
{
    const float alpha = 1.0f
                      - std::exp(-1.0f / (I2S_RATE_HZ * DEEMPHASIS_TAU_S));
    Interpolator<3, 36> upsample(INTERP_8K_24K_TAPS);
    std::vector<int16_t> output(input.size() * 3U);
    float state = 0.0f;

    for (size_t i = 0; i < input.size(); i++) {
        state += alpha * ((float)input[i] - state);
        upsample((int16_t)state, &output[i * 3U]);
    }

    return output;
}

TEST_CASE("AX.25 AFSK modulator preserves 1200-baud duration", "[ax25][afsk]")
{
    const uint8_t frame[] = { 0xFFU, 0x00U };
    struct ax25_modulator modulator;
    std::vector<int16_t> samples(640U);

    REQUIRE(ax25_modulator_init(&modulator, frame, sizeof(frame), 16U, 48000U,
                                12000U));
    REQUIRE(ax25_modulator_generate(&modulator, samples.data(), samples.size())
            == 640U);
    REQUIRE(ax25_modulator_generate(&modulator, samples.data(), 1U) == 0U);
}

TEST_CASE("AX.25 AFSK modulator rejects an undersized frame buffer",
          "[ax25][afsk]")
{
    const uint8_t frame[] = { 0x00U };
    struct ax25_modulator modulator;

    REQUIRE_FALSE(ax25_modulator_init(&modulator, frame, sizeof(frame), 9U,
                                      48000U, 12000U));
}

TEST_CASE("AX.25 AFSK receiver finds arbitrary sample phase", "[ax25][afsk]")
{
    const struct ax25_address destination = { { "APRS" }, 0U, false };
    const struct ax25_address source = { { "N0CALL" }, 7U, false };
    const uint8_t information[] = { '!', '>' };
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
                                    frameBits * 20U)
            == frameBits * 20U);

    struct ax25_afsk_decoder decoder;
    REQUIRE(ax25_afsk_decoder_init(&decoder, 24000U));
    struct ax25_address decodedDestination = {};
    struct ax25_address decodedSource = {};
    uint8_t decodedInformation[16] = {};
    size_t decodedLength = 0U;
    bool found = false;
    for (size_t offset = 0U; offset < samples.size(); offset += 480U) {
        const size_t count = std::min((size_t)480U, samples.size() - offset);
        if (ax25_afsk_decoder_process(
                &decoder, samples.data() + offset, count, &decodedDestination,
                &decodedSource, nullptr, decodedInformation,
                sizeof(decodedInformation), &decodedLength)) {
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

TEST_CASE("AX.25 AFSK receiver decodes unsigned ADC samples", "[ax25][afsk]")
{
    const struct ax25_address destination = { { "APRS" }, 0U, false };
    const struct ax25_address source = { { "N0CALL" }, 7U, false };
    const uint8_t information[] = { '>', 'A', 'D', 'C' };
    uint8_t frame[128] = {};
    size_t frameBits = 0U;

    REQUIRE(ax25_encode_ui(&destination, &source, nullptr, 0U, information,
                           sizeof(information), frame, sizeof(frame),
                           &frameBits));

    // A 12-bit ADC without the DC removed: mid-scale 2048, +-300 of audio,
    // the receiver open for 100 ms before the frame
    const size_t lead = 2400U;
    std::vector<int16_t> samples(lead + frameBits * 20U, 0);
    struct ax25_modulator modulator;
    REQUIRE(ax25_modulator_init(&modulator, frame, sizeof(frame), frameBits,
                                24000U, 300U));
    REQUIRE(ax25_modulator_generate(&modulator, samples.data() + lead,
                                    frameBits * 20U)
            == frameBits * 20U);
    for (int16_t &sample : samples)
        sample = (int16_t)(sample + 2048);

    struct ax25_afsk_decoder decoder;
    REQUIRE(ax25_afsk_decoder_init(&decoder, 24000U));
    struct ax25_address decodedDestination = {};
    struct ax25_address decodedSource = {};
    uint8_t decodedInformation[16] = {};
    size_t decodedLength = 0U;
    bool found = false;
    for (size_t offset = 0U; offset < samples.size(); offset += 480U) {
        const size_t count = std::min((size_t)480U, samples.size() - offset);
        if (ax25_afsk_decoder_process(
                &decoder, samples.data() + offset, count, &decodedDestination,
                &decodedSource, nullptr, decodedInformation,
                sizeof(decodedInformation), &decodedLength)) {
            found = true;
            break;
        }
    }

    REQUIRE(found);
    REQUIRE(decodedLength == sizeof(information));
    REQUIRE(std::equal(std::begin(information), std::end(information),
                       decodedInformation));
}

TEST_CASE("AX.25 AFSK receiver decodes de-emphasised 8 kHz audio upsampled",
          "[ax25][afsk]")
{
    const struct ax25_address destination = { { "APRS" }, 0U, false };
    const struct ax25_address source = { { "N0CALL" }, 7U, false };
    const uint8_t information[] = { '!', '>', 'T', 'A', 'P' };
    uint8_t frame[128] = {};
    size_t frameBits = 0U;

    REQUIRE(ax25_encode_ui(&destination, &source, nullptr, 0U, information,
                           sizeof(information), frame, sizeof(frame),
                           &frameBits));

    std::vector<int16_t> narrow(frameBits * 7U + 100U, 0);
    struct ax25_modulator modulator;
    REQUIRE(ax25_modulator_init(&modulator, frame, sizeof(frame), frameBits,
                                8000U, 20000U));
    const size_t generated = ax25_modulator_generate(
        &modulator, narrow.data() + 50U, narrow.size() - 100U);
    REQUIRE(generated > frameBits * 6U);

    // 0.4: a low pass on top, as a narrow channel has: 9 dB between the tones
    const float lowPass = GENERATE(1.0f, 0.4f);
    float filtered = 0.0f;
    for (int16_t &sample : narrow) {
        filtered += lowPass * ((float)sample - filtered);
        sample = (int16_t)filtered;
    }

    const std::vector<int16_t> samples = deemphasiseAndUpsample(narrow);

    struct ax25_afsk_decoder decoder;
    REQUIRE(ax25_afsk_decoder_init(&decoder, 24000U));
    struct ax25_address decodedDestination = {};
    struct ax25_address decodedSource = {};
    uint8_t decodedInformation[16] = {};
    size_t decodedLength = 0U;
    bool found = false;
    for (size_t offset = 0U; offset < samples.size(); offset += 480U) {
        const size_t count = std::min((size_t)480U, samples.size() - offset);
        if (ax25_afsk_decoder_process(
                &decoder, samples.data() + offset, count, &decodedDestination,
                &decodedSource, nullptr, decodedInformation,
                sizeof(decodedInformation), &decodedLength)) {
            found = true;
            break;
        }
    }

    REQUIRE(found);
    REQUIRE(std::string(decodedSource.callsign) == "N0CALL");
    REQUIRE(decodedLength == sizeof(information));
    REQUIRE(std::equal(std::begin(information), std::end(information),
                       decodedInformation));
}

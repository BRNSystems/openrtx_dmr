/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <vector>

#include "protocols/data/pocsag.h"
#include "protocols/data/pocsag_modulator.h"

TEST_CASE("POCSAG encodes and decodes an alphanumeric page", "[pocsag]")
{
    constexpr uint32_t capcode = 123456U;
    const char message[] = "OPENRTX TEST";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0;
    struct pocsag_address sender = {};
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U];

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    REQUIRE(frameSize == sizeof(frame));
    REQUIRE(pocsag_decode(frame, frameSize, capcode, &sender, decoded,
                          sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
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
    REQUIRE_FALSE(
        pocsag_encode(1U, "TEST", frame, sizeof(frame) - 1U, &frameSize));
    REQUIRE_FALSE(pocsag_encode(1U, "", frame, sizeof(frame), &frameSize));
}

TEST_CASE("POCSAG NRZ samples preserve MSB-first bit timing", "[pocsag]")
{
    const uint8_t frame[] = { 0xA0U };
    struct pocsag_modulator modulator;
    int16_t samples[320];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 12000, false));
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));
    REQUIRE(samples[0] == -12000);
    REQUIRE(samples[39] == -12000);
    REQUIRE(samples[40] == 12000);
    REQUIRE(samples[79] == 12000);
    REQUIRE(samples[80] == -12000);
    REQUIRE(pocsag_modulator_generate(&modulator, samples, 1U) == 0U);
}

TEST_CASE("POCSAG pre-compensation boosts transitions and settles", "[pocsag]")
{
    // Inverted: one bit high, then a long run low: 1000 0000 0000 ...
    const uint8_t frame[] = { 0x80U, 0x00U, 0x00U, 0x00U };
    struct pocsag_modulator modulator;
    int16_t samples[32 * 40];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 8000, true));
    pocsag_modulator_set_compensation(&modulator, 256U, 1000U);
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));

    // The step at the first transition overshoots, then decays to the level
    REQUIRE(samples[40] < -12000);
    REQUIRE(samples[40] >= -3 * 8000);
    REQUIRE(samples[1279] < -7600);
    REQUIRE(samples[1279] > -8400);
    REQUIRE(samples[41] < samples[1279]);
}

TEST_CASE("POCSAG NRZ sample polarity can be inverted", "[pocsag]")
{
    const uint8_t frame[] = { 0x80U };
    struct pocsag_modulator modulator;
    int16_t samples[40];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 10000, true));
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));
    REQUIRE(samples[0] == 10000);
    REQUIRE(samples[39] == 10000);
}

TEST_CASE("POCSAG discriminator decodes generated NRZ samples", "[pocsag]")
{
    constexpr uint32_t capcode = 123456U;
    const char message[] = "PAGE TEST";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0U;
    struct pocsag_modulator modulator;
    struct pocsag_demodulator demodulator;
    std::vector<int16_t> samples(POCSAG_MAX_FRAME_SIZE * 8U * 20U);
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U] = {};
    struct pocsag_address sender = {};

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    REQUIRE(pocsag_modulator_init(&modulator, frame, frameSize, 24000U, 1200U,
                                  12000, false));
    const size_t sampleCount =
        pocsag_modulator_generate(&modulator, samples.data(), samples.size());
    REQUIRE(sampleCount == frameSize * 8U * 20U);
    REQUIRE(pocsag_demodulator_init(&demodulator, 24000U, 1200U));
    REQUIRE(pocsag_demodulator_process(&demodulator, samples.data(),
                                       sampleCount, &sender, decoded,
                                       sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
    REQUIRE(std::strcmp(decoded, message) == 0);

    REQUIRE(pocsag_modulator_init(&modulator, frame, frameSize, 24000U, 1200U,
                                  12000, true));
    const size_t invertedSampleCount =
        pocsag_modulator_generate(&modulator, samples.data(), samples.size());
    REQUIRE(invertedSampleCount == sampleCount);
    REQUIRE(pocsag_demodulator_init(&demodulator, 24000U, 1200U));
    decoded[0] = '\0';
    sender = {};
    REQUIRE(pocsag_demodulator_process(&demodulator, samples.data(),
                                       invertedSampleCount, &sender, decoded,
                                       sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
    REQUIRE(std::strcmp(decoded, message) == 0);
}
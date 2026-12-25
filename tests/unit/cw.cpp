/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/cw.h"

static constexpr uint32_t SAMPLE_RATE = 24000U;
static constexpr uint16_t TONE_HZ = 700U;

/*
 * Keyed audio of a message at 20 wpm: the tone at amplitude around level,
 * level alone between the marks, and 200 ms of level after.
 */
static std::vector<int16_t> keyedAudio(const char *message,
                                       const double amplitude,
                                       const int16_t level)
{
    struct ook_pulse pulses[CW_MAX_TEXT_LENGTH * 13U];
    size_t pulseCount = 0U;
    REQUIRE(cw_encode(message, strlen(message), 20U, pulses,
                      CW_MAX_TEXT_LENGTH * 13U, &pulseCount));

    std::vector<int16_t> samples;
    uint32_t phase = 0U;
    const uint32_t phaseStep =
        (uint32_t)((uint64_t)TONE_HZ * 0x100000000ULL / SAMPLE_RATE);
    for (size_t pulse = 0U; pulse < pulseCount; pulse++) {
        const size_t duration = (size_t)pulses[pulse].duration_us * SAMPLE_RATE
                              / 1000000U;
        for (size_t i = 0U; i < duration; i++) {
            if (pulses[pulse].carrier_on) {
                const double angle =
                    (double)phase
                    * (2.0 * 3.14159265358979323846 / 4294967296.0);
                samples.push_back(
                    (int16_t)(level + amplitude * std::sin(angle)));
                phase += phaseStep;
            } else {
                samples.push_back(level);
            }
        }
    }
    samples.insert(samples.end(), SAMPLE_RATE / 5U, level);
    return samples;
}

static std::string decodeKeyed(const std::vector<int16_t> &samples)
{
    struct cw_decoder decoder;
    REQUIRE(cw_decoder_init(&decoder, SAMPLE_RATE, 20U, TONE_HZ));
    char decoded[16] = {};
    const size_t decodedCount = cw_decoder_process(
        &decoder, samples.data(), samples.size(), decoded, sizeof(decoded));
    return std::string(decoded, decodedCount);
}

TEST_CASE("CW encodes dot, dash, and word gaps", "[cw]")
{
    struct ook_pulse pulses[8];
    size_t count = 0U;

    REQUIRE(cw_encode("E T", 3U, 20U, pulses, 8U, &count));
    REQUIRE(count == 5U);
    REQUIRE(pulses[0].carrier_on);
    REQUIRE(pulses[0].duration_us == 60000U);
    REQUIRE_FALSE(pulses[1].carrier_on);
    REQUIRE(pulses[1].duration_us == 60000U);
    REQUIRE_FALSE(pulses[2].carrier_on);
    REQUIRE(pulses[2].duration_us == 360000U);
    REQUIRE(pulses[3].carrier_on);
    REQUIRE(pulses[3].duration_us == 180000U);
}

TEST_CASE("CW rejects unsupported characters and short buffers", "[cw]")
{
    struct ook_pulse pulses[4];
    size_t count = 99U;

    REQUIRE_FALSE(cw_encode("HELLO?", 6U, 20U, pulses, 4U, &count));
    REQUIRE(count == 0U);
    REQUIRE_FALSE(cw_encode("@", 1U, 20U, pulses, 4U, &count));
    REQUIRE_FALSE(cw_encode("E", 1U, 4U, pulses, 4U, &count));
}

TEST_CASE("CW accepts lowercase text and supported punctuation", "[cw]")
{
    struct ook_pulse pulses[CW_MAX_TEXT_LENGTH * 13U];
    size_t count = 0U;

    REQUIRE(
        cw_encode("sos?", 4U, 15U, pulses, CW_MAX_TEXT_LENGTH * 13U, &count));
    REQUIRE(count == 30U);
    REQUIRE(pulses[0].carrier_on);
    REQUIRE(pulses[0].duration_us == 80000U);
}

TEST_CASE("CW audio decoder recovers keyed text", "[cw]")
{
    REQUIRE(decodeKeyed(keyedAudio("ET E", 12000.0, 0)) == "ET E");
}

TEST_CASE("CW audio decoder takes unsigned ADC samples", "[cw]")
{
    // A 12-bit ADC without the DC removed: mid-scale 2048, +-300 of audio,
    // the receiver open for 100 ms before the first mark
    std::vector<int16_t> samples(SAMPLE_RATE / 10U, 2048);
    const std::vector<int16_t> keyed = keyedAudio("ET E", 300.0, 2048);
    samples.insert(samples.end(), keyed.begin(), keyed.end());
    REQUIRE(decodeKeyed(samples) == "ET E");
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstring>
#include <string>
#include <algorithm>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/cw.h"

static constexpr uint32_t SAMPLE_RATE = 24000U;
static constexpr uint16_t TONE_HZ = 700U;

/*
 * Keyed audio of a message, 20 wpm and 700 Hz unless told: the tone at amplitude around level,
 * level alone between the marks, and 200 ms of level after.
 */
static std::vector<int16_t> keyedAudio(const char *message,
                                       const double amplitude,
                                       const int16_t level,
                                       const uint8_t wpm = 20U,
                                       const uint16_t toneHz = TONE_HZ)
{
    struct ook_pulse pulses[CW_MAX_TEXT_LENGTH * 13U];
    size_t pulseCount = 0U;
    REQUIRE(cw_encode(message, strlen(message), wpm, pulses,
                      CW_MAX_TEXT_LENGTH * 13U, &pulseCount));

    std::vector<int16_t> samples;
    uint32_t phase = 0U;
    const uint32_t phaseStep =
        (uint32_t)((uint64_t)toneHz * 0x100000000ULL / SAMPLE_RATE);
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
    std::string text;
    for (size_t i = 0U; i < samples.size(); i += 480U) {
        char decoded[16];
        const size_t count = cw_decoder_process(
            &decoder, &samples[i], std::min<size_t>(480U, samples.size() - i),
            decoded, sizeof(decoded));
        text.append(decoded, count);
    }
    return text;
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

static const char MESSAGE[] = "CQ TEST DE N0CALL THE QUICK BROWN FOX 0123456789";

/// Text of the message after a second of silence, without the space at the end.
static std::string decodeMessage(std::vector<int16_t> samples)
{
    samples.insert(samples.end(), SAMPLE_RATE, 0);
    std::string text = decodeKeyed(samples);
    while (!text.empty() && (text.back() == ' '))
        text.pop_back();
    return text;
}

TEST_CASE("CW audio decoder follows the speed of the sender", "[cw]")
{
    // Set to 20 words per minute
    for (uint8_t wpm = 15U; wpm <= 50U; wpm += 5U) {
        INFO("wpm " << (int)wpm);
        CHECK(decodeMessage(keyedAudio(MESSAGE, 8000.0, 0, wpm)) == MESSAGE);
    }

    // Slower than half of it the first characters may be lost
    for (uint8_t wpm = 5U; wpm < 15U; wpm += 3U) {
        INFO("wpm " << (int)wpm);
        const std::string text =
            decodeMessage(keyedAudio(MESSAGE, 8000.0, 0, wpm));
        const std::string end = std::string(MESSAGE).substr(8);
        REQUIRE(text.size() >= end.size());
        CHECK(text.substr(text.size() - end.size()) == end);
    }
}

TEST_CASE("CW audio decoder follows the pitch", "[cw]")
{
    for (uint16_t hz = 400U; hz <= 1000U; hz += 25U) {
        INFO("Hz " << hz);
        CHECK(decodeMessage(keyedAudio(MESSAGE, 8000.0, 0, 25U, hz)) == MESSAGE);
    }
}

TEST_CASE("CW audio decoder in noise", "[cw]")
{
    std::mt19937 rng(1);
    std::normal_distribution<double> noise(0.0, 4000.0);
    std::vector<int16_t> samples = keyedAudio(MESSAGE, 6000.0, 0, 25U);
    for (int16_t &sample : samples)
        sample += (int16_t)noise(rng);
    CHECK(decodeMessage(samples) == MESSAGE);

    // Noise alone, one minute, gives no text
    std::vector<int16_t> alone(SAMPLE_RATE * 60U);
    for (int16_t &sample : alone)
        sample = (int16_t)noise(rng);
    CHECK(decodeKeyed(alone) == "");
}

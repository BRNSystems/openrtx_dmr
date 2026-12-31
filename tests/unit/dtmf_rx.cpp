/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "core/DtmfDecoder.hpp"
#include "core/code_squelch.h"
#include "protocols/data/dtmf.h"

static constexpr double RATE = 8000.0;

struct Audio {
    std::vector<int16_t> samples;
    std::mt19937 rng{ 1 };

    /// Two tones with noise; silence with level 0.
    void pair(const double low, const double high, const double ms,
              const double lowLevel, const double highLevel,
              const double noise)
    {
        std::normal_distribution<double> dist(0.0, 1.0);
        const size_t count = RATE * ms / 1000.0;
        for (size_t i = 0; i < count; i++) {
            const double t = 2.0 * M_PI * i / RATE;
            const double v = lowLevel * std::sin(low * t)
                           + highLevel * std::sin(high * t) + noise * dist(rng);
            samples.push_back(std::max(-32768.0, std::min(32767.0, v)));
        }
    }

    void digits(const char *text, const double onMs, const double offMs,
                const double level = 4000.0, const double noise = 0.0,
                const double twist = 1.0, const double pitch = 1.0)
    {
        for (; *text != '\0'; text++) {
            uint16_t low;
            uint16_t high;
            REQUIRE(dtmf_frequencies(*text, &low, &high));
            pair(low * pitch, high * pitch, onMs, level, level * twist, noise);
            pair(0, 0, offMs, 0, 0, noise);
        }
    }
};

/// Digits decoded, in pieces of a size that fits no block.
static std::string decode(const Audio &audio, int *added = nullptr)
{
    DtmfDecoder decoder;
    int count = 0;

    for (size_t i = 0; i < audio.samples.size(); i += 53) {
        const size_t n = std::min<size_t>(53, audio.samples.size() - i);
        count += decoder.update(&audio.samples[i], n);
    }
    if (added != nullptr)
        *added = count;

    return decoder.digits();
}

TEST_CASE("DTMF digits are received", "[fm][dtmf]")
{
    Audio audio;

    SECTION("All sixteen")
    {
        audio.digits("12345678", 80, 80);
        REQUIRE(decode(audio) == "12345678");
        Audio rest;
        rest.digits("90ABCD*#", 80, 80);
        REQUIRE(decode(rest) == "90ABCD*#");
    }

    SECTION("Short digits and the same one twice")
    {
        audio.digits("1155", 50, 50);
        REQUIRE(decode(audio) == "1155");
    }

    SECTION("A long digit counts once")
    {
        audio.digits("7", 3000, 100);
        int added;
        REQUIRE(decode(audio, &added) == "7");
        REQUIRE(added == 1);
    }

    SECTION("With noise, a slope and tones off by 1.5 %")
    {
        audio.digits("2580", 80, 80, 4000, 1200);
        REQUIRE(decode(audio) == "2580");
        Audio slope;
        slope.digits("147", 80, 80, 4000, 0, 0.4);
        REQUIRE(decode(slope) == "147");
        Audio steep;
        steep.digits("147", 80, 80, 2000, 0, 2.5);
        REQUIRE(decode(steep) == "147");
        Audio pitch;
        pitch.digits("369#", 80, 80, 4000, 0, 1.0, 1.015);
        REQUIRE(decode(pitch) == "369#");
    }

    SECTION("A pause starts anew, and only the last digits stay")
    {
        audio.digits("12", 80, 80);
        audio.pair(0, 0, 2500, 0, 0, 0);
        audio.digits("34", 80, 80);
        REQUIRE(decode(audio) == "34");
        Audio many;
        many.digits("12345678901234", 80, 80);
        REQUIRE(decode(many) == "45678901234");
    }
}

TEST_CASE("What is no DTMF gives no digit", "[fm][dtmf]")
{
    Audio audio;
    int added = 0;

    SECTION("Noise, as of an open squelch")
    {
        audio.pair(0, 0, 120000, 0, 0, 6000);
    }

    SECTION("One tone alone, too short a digit, too quiet a one")
    {
        audio.pair(770, 0, 500, 5000, 0, 0);
        audio.pair(0, 1336, 500, 0, 5000, 0);
        audio.pair(770, 1336, 15, 5000, 5000, 0);
        audio.pair(0, 0, 200, 0, 0, 0);
        audio.pair(770, 1336, 200, 50, 50, 0);
    }

    SECTION("Voiced sounds: harmonics of a gliding pitch")
    {
        double phase = 0.0;
        for (size_t i = 0; i < 120 * RATE; i++) {
            const double t = i / RATE;
            phase += 2.0 * M_PI * (150.0 + 70.0 * std::sin(1.7 * t)) / RATE;
            const double formant = 700.0 + 400.0 * std::sin(2.9 * t);
            double v = 0.0;
            for (int h = 1; h < 16; h++) {
                const double hz = h * (150.0 + 70.0 * std::sin(1.7 * t));
                const double d = (hz - formant) / 250.0;
                const double e = (hz - 1500.0) / 300.0;
                v += (std::exp(-d * d) + 0.6 * std::exp(-e * e))
                   * std::sin(h * phase);
            }
            audio.samples.push_back(4000.0 * v);
        }
    }

    decode(audio, &added);
    REQUIRE(added == 0);
}

TEST_CASE("Codes that open the squelch", "[fm][codesql]")
{
    REQUIRE(codeSquelch_matches(CODE_SQL_SELCALL, true, "12345", "12345"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_SELCALL, true, "12346",
                                      "12345"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_SELCALL, true, "", ""));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_SELCALL, false, "12345",
                                      "12345"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_DTMF, true, "12345", "12345"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_OFF, true, "12345", "12345"));

    REQUIRE(codeSquelch_matches(CODE_SQL_DTMF, false, "123", "123"));
    REQUIRE(codeSquelch_matches(CODE_SQL_DTMF, false, "99*12A", "12a"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_DTMF, false, "1234", "123"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_DTMF, false, "23", "123"));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_DTMF, false, "123", ""));
    REQUIRE_FALSE(codeSquelch_matches(CODE_SQL_DTMF, false, "12X", "12X"));
}

TEST_CASE("The code squelch closes some time after the last signal",
          "[fm][codesql]")
{
    struct codeSquelch sql = {};
    const uint32_t start = 0xFFFFF000; // The clock wraps on the way

    const auto update = [&](const uint32_t ms, const bool signal) {
        return codeSquelch_update(&sql, CODE_SQL_DTMF, CODE_SQL_HOLD_10S,
                                  signal, start + ms);
    };

    REQUIRE_FALSE(update(0, true));
    codeSquelch_open(&sql, start);
    REQUIRE(update(9999, false));
    REQUIRE(update(9999, true));
    REQUIRE(update(19998, false));
    REQUIRE_FALSE(update(19999, false));
    REQUIRE_FALSE(update(20000, true));

    // Switched off all is heard, and switched on again it starts closed
    codeSquelch_open(&sql, start);
    REQUIRE(codeSquelch_update(&sql, CODE_SQL_OFF, 0, true, start));
    REQUIRE_FALSE(update(1, true));
}

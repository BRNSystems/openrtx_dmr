/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "core/SelcallDecoder.hpp"

static constexpr double RATE = 8000.0;
static const uint8_t STANDARDS[] = { SELCALL_ZVEI1, SELCALL_CCIR, SELCALL_EEA };

struct Signal {
    std::vector<int16_t> samples;
    std::mt19937 rng{ 1 };
    double phase = 0.0;

    void tone(const double hz, const double ms, const double level,
              const double noise = 0.0)
    {
        std::normal_distribution<double> dist(0.0, 1.0);
        const size_t count = RATE * ms / 1000.0;
        for (size_t i = 0; i < count; i++) {
            phase += 2.0 * M_PI * hz / RATE;
            const double v = level * std::sin(phase) + noise * dist(rng);
            samples.push_back(std::max(-32768.0, std::min(32767.0, v)));
        }
    }

    /// An ID as the sender of the firmware makes it.
    void id(const uint8_t standard, const char *digits,
            const double level = 5000.0, const double noise = 0.0,
            const double pitch = 1.0, const double length = 1.0)
    {
        struct rogerNote note;
        for (size_t i = 0; selcall_note(standard, digits, i, &note); i++)
            tone(note.freqHz * pitch, note.ms * length, level, noise);
    }

    void silence(const double ms, const double noise = 0.0)
    {
        tone(0.0, ms, 0.0, noise);
    }
};

/// All IDs found, given in blocks as the audio loop gives them.
static std::vector<std::string> decode(const uint8_t standard,
                                       const Signal &signal,
                                       const size_t blockLen = 160)
{
    SelcallDecoder decoder(standard);
    std::vector<std::string> found;
    const std::vector<int16_t> &s = signal.samples;

    for (size_t pos = 0; pos < s.size(); pos += blockLen) {
        if (decoder.update(s.data() + pos, std::min(blockLen, s.size() - pos)))
            found.push_back(decoder.id());
    }

    return found;
}

using Ids = std::vector<std::string>;

TEST_CASE("Selcall IDs of all standards are decoded", "[selcall]")
{
    for (uint8_t standard : STANDARDS) {
        for (const char *id : { "12345", "67890", "11223", "11111", "00000",
                                "98789", "90210" }) {
            // Any position of the tones against the looks
            for (int offset = 0; offset < 10; offset++) {
                Signal signal;
                signal.silence(30 + offset);
                signal.id(standard, id);
                signal.silence(100);
                REQUIRE(decode(standard, signal) == Ids{ id });
            }
        }
    }
}

TEST_CASE("Selcall IDs follow each other and noise", "[selcall]")
{
    for (uint8_t standard : STANDARDS) {
        Signal signal;
        signal.silence(500, 3000.0);
        signal.id(standard, "12345");
        signal.silence(200, 3000.0);
        signal.id(standard, "54321");
        signal.silence(200);
        for (size_t blockLen : { 1, 7, 80, 160, 1000 })
            REQUIRE(decode(standard, signal, blockLen)
                    == Ids{ "12345", "54321" });
    }
}

TEST_CASE("Selcall IDs off in pitch, length, level and with noise", "[selcall]")
{
    for (uint8_t standard : STANDARDS) {
        for (double pitch : { 0.99, 1.01 }) {
            for (double length : { 0.9, 1.1 }) {
                for (double level : { 600.0, 30000.0 }) {
                    Signal signal;
                    signal.silence(33);
                    // 10 dB of signal to noise
                    signal.id(standard, "13579", level, level * 0.22, pitch,
                              length);
                    signal.silence(100);
                    INFO("standard " << int(standard) << " pitch " << pitch
                                     << " length " << length << " level "
                                     << level);
                    REQUIRE(decode(standard, signal) == Ids{ "13579" });
                }
            }
        }
    }
}

TEST_CASE("Selcall decoder ignores what is no ID", "[selcall]")
{
    for (uint8_t standard : STANDARDS) {
        const double ms = selcall_toneMs(standard);
        Signal signal;

        // Four digits, six tones, tones too long, too short, a repeat first
        for (int tones : { 4, 6 }) {
            for (int i = 0; i < tones; i++)
                signal.tone(selcall_toneHz(standard, i + 1), ms, 5000.0);
            signal.silence(200);
        }
        signal.id(standard, "12345", 5000.0, 0.0, 1.0, 2.5);
        signal.silence(200);
        signal.id(standard, "12345", 5000.0, 0.0, 1.0, 0.25);
        signal.silence(200);
        for (int tone : { 10, 1, 2, 3, 4 })
            signal.tone(selcall_toneHz(standard, tone), ms, 5000.0);
        signal.silence(200);

        // Below the level of any signal
        signal.id(standard, "12345", 100.0);
        signal.silence(200);
        REQUIRE(decode(standard, signal).empty());
    }

    Signal signal;
    signal.id(SELCALL_ZVEI1, "12345");
    signal.silence(200);
    REQUIRE(decode(SELCALL_OFF, signal).empty());
    REQUIRE(decode(SELCALL_COUNT, signal).empty());
    REQUIRE(decode(SELCALL_CCIR, signal).empty());
}

TEST_CASE("Selcall decoder finds nothing in noise and voice", "[selcall]")
{
    Signal signal;
    signal.silence(60000, 5000.0);

    // Like voice: a gliding pitch with harmonics, 4 syllables a second
    double pitch = 0.0;
    for (size_t i = 0; i < (RATE * 60); i++) {
        const double t = i / RATE;
        pitch += 2.0 * M_PI * (140.0 + 50.0 * std::sin(2.3 * t)) / RATE;
        double v = 0.0;
        for (int h = 1; h <= 20; h++) {
            const double formant = 6.0 + 5.0 * std::sin(7.1 * t);
            v += std::sin(h * pitch) * std::exp(-std::fabs(h - formant) / 2.0);
        }
        signal.samples.push_back(4000.0 * v
                                 * std::fabs(std::sin(2 * M_PI * 2.0 * t)));
    }

    // A melody: tones that change as fast as those of an ID
    for (int i = 0; i < 1000; i++)
        signal.tone(1000 + (signal.rng() % 1700), 30 + (signal.rng() % 200),
                    5000.0);

    for (uint8_t standard : STANDARDS) {
        const Ids found = decode(standard, signal);
        INFO("standard " << int(standard) << ": " << found.size());
        REQUIRE(found.empty());
    }
}

TEST_CASE("A station called by its ID is heard by its decoder", "[selcall]")
{
    for (const uint8_t standard : STANDARDS) {
        for (const char *id : { "12345", "11223", "00000", "98889" }) {
            INFO("standard " << (int)standard << ", ID " << id);
            struct selcall_generator gen;
            REQUIRE(selcall_startCall(&gen, standard, id, 8000));

            SelcallDecoder decoder(standard);
            int16_t block[160];
            size_t count;
            size_t total = 0;
            std::string heard;
            do {
                count = selcall_render(&gen, block, 160);
                total += count;
                std::fill(block + count, block + 160, 0);
                if (decoder.update(block, 160))
                    heard = decoder.id();
            } while (count == 160);
            std::fill(block, block + 160, 0);
            for (int i = 0; i < 25; i++) {
                if (decoder.update(block, 160))
                    heard = decoder.id();
            }

            CHECK(heard == id);
            CHECK(total == 4000U + 5U * 8U * selcall_toneMs(standard));
        }
    }

    struct selcall_generator gen;
    CHECK_FALSE(selcall_startCall(&gen, SELCALL_OFF, "12345", 8000));
    CHECK_FALSE(selcall_startCall(&gen, SELCALL_CCIR, "12a45", 8000));
    CHECK_FALSE(selcall_valid("1234", 4));
    CHECK_FALSE(selcall_valid("123456", 6));
}

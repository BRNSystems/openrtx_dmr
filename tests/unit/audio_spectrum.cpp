/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "core/audio_spectrum.h"

static constexpr double TWO_PI = 6.283185307179586;

/*
 * A block of two sines, in the pieces the audio loop gives.
 */
static void feedTones(const double hz, const double amplitude,
                      const double otherHz, const double other)
{
    static constexpr size_t PIECE = 160;
    int16_t piece[PIECE];

    for (size_t start = 0; start < SPECTRUM_SAMPLES; start += PIECE) {
        for (size_t i = 0; i < PIECE; i++) {
            const double t = (double)(start + i) / SPECTRUM_RATE;
            piece[i] = (int16_t)((amplitude * std::sin(TWO_PI * hz * t))
                                 + (other * std::sin(TWO_PI * otherHz * t)));
        }
        audioSpectrum_feed(piece, PIECE, SPECTRUM_RATE);
    }
}

TEST_CASE("The spectrum of tones", "[spectrum]")
{
    struct audioSpectrum s = {};

    REQUIRE_FALSE(audioSpectrum_isOpen());
    REQUIRE_FALSE(audioSpectrum_update(&s));
    REQUIRE(audioSpectrum_open() == 0);
    REQUIRE(audioSpectrum_isOpen());
    REQUIRE_FALSE(audioSpectrum_update(&s));

    for (const double hz : { 300.0, 1000.0, 1234.0, 2750.0, 3500.0 }) {
        INFO(hz << " Hz");
        feedTones(hz, 16384.0, 0.0, 0.0);
        REQUIRE(audioSpectrum_update(&s));
        REQUIRE(std::abs((int)s.strongest - (int)hz) <= 5);

        // Half of full scale; the window costs up to 1.5 dB between two bins
        const size_t bin = (size_t)((hz / 31.25) + 0.5);
        REQUIRE(s.level[bin] <= -5);
        REQUIRE(s.level[bin] >= -8);
        // Nothing far from it
        REQUIRE(s.level[(bin + 40) % SPECTRUM_BINS] < -60);
    }

    SECTION("a weak one next to a strong one")
    {
        feedTones(1000.0, 16384.0, 2000.0, 164.0);
        REQUIRE(audioSpectrum_update(&s));
        REQUIRE(s.level[64] >= -48);
        REQUIRE(s.level[64] <= -44);
    }

    SECTION("silence, and peaks that fall")
    {
        feedTones(0.0, 0.0, 0.0, 0.0);
        REQUIRE(audioSpectrum_update(&s));
        REQUIRE(s.level[112] == SPECTRUM_FLOOR);
        REQUIRE(s.peak[112] >= -9);
        REQUIRE(s.peak[112] < 0);
    }

    audioSpectrum_close();
    audioSpectrum_close();
    REQUIRE_FALSE(audioSpectrum_isOpen());
}

static uint32_t countTone(const double hz, const double amplitude,
                          const double noise, const double offset)
{
    static struct audioSpectrum s;
    std::vector<int16_t> samples(3 * SPECTRUM_RATE);
    unsigned int random = 1;

    for (size_t i = 0; i < samples.size(); i++) {
        random = (random * 1103515245U) + 12345U;
        const double wild = ((double)((random >> 16) & 0x7FFF) / 16384.0) - 1;
        samples[i] =
            (int16_t)(offset + (noise * wild)
                      + (amplitude
                         * std::sin(TWO_PI * hz * (double)i / SPECTRUM_RATE)));
    }

    REQUIRE(audioSpectrum_open() == 0);
    audioSpectrum_feed(samples.data(), samples.size(), SPECTRUM_RATE);
    REQUIRE(audioSpectrum_update(&s));
    audioSpectrum_close();
    REQUIRE(s.wave[10] == samples[10]);
    return s.tone;
}

TEST_CASE("The frequency of a tone is counted", "[spectrum]")
{
    REQUIRE(countTone(1750.0, 8000, 0, 0) == 17500);
    REQUIRE(countTone(88.5, 8000, 0, 0) == 885);
    REQUIRE(countTone(1000.3, 8000, 0, 300) == 10003);
    // Noise of a tenth of it
    REQUIRE(std::abs((int)countTone(1234.5, 8000, 800, 0) - 12345) <= 2);
    REQUIRE(std::abs((int)countTone(67.0, 8000, 800, 0) - 670) <= 2);
    REQUIRE(countTone(1000.0, 100, 0, 0) == 0);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "core/RxFilter.hpp"
#include "core/ToneFinder.hpp"
#include "core/state.h"

static constexpr size_t RATE = 8000;
static constexpr size_t BLOCK = 160;
static constexpr double PI = 3.14159265358979;

static struct rxFilterConfig flat()
{
    return { 1000, 0, 0, 0, RX_NOTCH_OFF };
}

static std::vector<int16_t> tone(const double freq, const double amplitude,
                                 const size_t samples)
{
    std::vector<int16_t> out(samples);
    for (size_t i = 0; i < samples; i++)
        out[i] = (int16_t)lround(amplitude * sin(2 * PI * freq * i / RATE));
    return out;
}

/*
 * Speech-like: syllables of a gliding pitch with harmonics, and pauses.
 */
static std::vector<int16_t> speech(const double amplitude, const size_t samples)
{
    std::vector<int16_t> out(samples);
    std::mt19937 random(1);
    std::uniform_real_distribution<double> pitches(90, 160);
    static constexpr size_t SYLLABLE = RATE / 5;
    double phase = 0;
    double from = 120;
    double to = 120;

    for (size_t i = 0; i < samples; i++) {
        const double place = (double)(i % SYLLABLE) / SYLLABLE;
        if ((i % SYLLABLE) == 0) {
            from = pitches(random);
            to = pitches(random);
        }
        phase += 2 * PI * (from + (to - from) * place) / RATE;

        double value = 0;
        for (int h = 3; h < 20; h++)
            value += sin(h * phase) / h;
        out[i] = (int16_t)lround(amplitude * value * sin(PI * place));
    }
    return out;
}

static std::vector<int16_t> mix(const std::vector<int16_t> &a,
                                const std::vector<int16_t> &b)
{
    std::vector<int16_t> out(a.size());
    for (size_t i = 0; i < a.size(); i++)
        out[i] = (int16_t)(a[i] + b[i]);
    return out;
}

static void run(RxFilter &filter, std::vector<int16_t> &audio)
{
    for (size_t i = 0; (i + BLOCK) <= audio.size(); i += BLOCK)
        filter.process(audio.data() + i, BLOCK);
}

/*
 * Amplitude of a frequency in the last second.
 */
static double level(const std::vector<int16_t> &audio, const double freq)
{
    double re = 0;
    double im = 0;
    for (size_t i = audio.size() - RATE; i < audio.size(); i++) {
        re += audio[i] * cos(2 * PI * freq * i / RATE);
        im += audio[i] * sin(2 * PI * freq * i / RATE);
    }
    return 2 * sqrt((re * re) + (im * im)) / RATE;
}

static double gainDb(const struct rxFilterConfig &cfg, const double freq)
{
    RxFilter filter;
    std::vector<int16_t> audio = tone(freq, 4000, 2 * RATE);
    filter.configure(cfg);
    run(filter, audio);
    return 20 * log10(std::max(level(audio, freq), 0.01) / 4000);
}

TEST_CASE("Audio passes unchanged with every filter off", "[rx_filter]")
{
    RxFilter filter;
    std::vector<int16_t> audio = speech(8000, RATE);
    const std::vector<int16_t> before = audio;

    filter.configure(flat());
    run(filter, audio);
    REQUIRE(audio == before);
}

TEST_CASE("The equalizer raises and lowers its bands", "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();

    SECTION("Bass")
    {
        cfg.bass = 4;
        REQUIRE(gainDb(cfg, 100) == Catch::Approx(12).margin(1));
        REQUIRE(gainDb(cfg, 400) == Catch::Approx(6).margin(0.5));
        REQUIRE(gainDb(cfg, 2500) == Catch::Approx(0).margin(0.5));
        cfg.bass = -4;
        REQUIRE(gainDb(cfg, 100) == Catch::Approx(-12).margin(1));
    }

    SECTION("Mid")
    {
        cfg.mid = 2;
        REQUIRE(gainDb(cfg, 1000) == Catch::Approx(6).margin(0.2));
        REQUIRE(gainDb(cfg, 150) == Catch::Approx(0).margin(0.5));
        cfg.mid = -2;
        REQUIRE(gainDb(cfg, 1000) == Catch::Approx(-6).margin(0.2));
    }

    SECTION("Treble")
    {
        cfg.treble = 4;
        REQUIRE(gainDb(cfg, 3600) == Catch::Approx(12).margin(1));
        REQUIRE(gainDb(cfg, 2200) == Catch::Approx(6).margin(0.5));
        REQUIRE(gainDb(cfg, 400) == Catch::Approx(0).margin(0.5));
        cfg.treble = -4;
        REQUIRE(gainDb(cfg, 3600) == Catch::Approx(-12).margin(1));
    }
}

TEST_CASE("The discriminator gets the sound of FM voice", "[rx_filter]")
{
    // Against 1000 Hz: 6 dB an octave, and the CTCSS tones gone
    static constexpr struct {
        double freq;
        double db;
        double margin;
    } points[] = {
        { 100, -18.5, 1 }, { 500, 3.5, 1 }, { 1000, 0, 0.5 },
        { 2000, -5, 1 },   { 3000, -7, 1 },
    };

    for (const auto &point : points) {
        RxFilter filter;
        std::vector<int16_t> audio = tone(point.freq, 4000, 2 * RATE);
        filter.configure(flat());
        filter.takeDiscriminator();
        run(filter, audio);
        CAPTURE(point.freq);
        CHECK(20 * log10(level(audio, point.freq) / 4000)
              == Catch::Approx(point.db).margin(point.margin));
    }
}

TEST_CASE("Full scale audio does not overflow with every band up",
          "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();
    cfg.bass = RX_EQ_STEPS;
    cfg.mid = RX_EQ_STEPS;
    cfg.treble = RX_EQ_STEPS;

    for (const double freq : { 300.0, 1000.0, 2500.0 }) {
        RxFilter filter;
        std::vector<int16_t> audio = tone(freq, 32767, 2 * RATE);
        filter.configure(cfg);
        run(filter, audio);

        // An overflow would jump from one end to the other
        const double step = 2 * PI * freq / RATE * 32767;
        int largest = 0;
        for (size_t i = RATE + 1; i < audio.size(); i++)
            largest = std::max(largest, abs(audio[i] - audio[i - 1]));
        REQUIRE(largest < (step * 1.2));
        REQUIRE(level(audio, freq) > 30000);
    }
}

TEST_CASE("The gain comes back after a peak", "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();
    cfg.mid = RX_EQ_STEPS;

    RxFilter filter;
    filter.configure(cfg);
    std::vector<int16_t> loud = tone(1000, 32767, RATE);
    run(filter, loud);
    std::vector<int16_t> quiet = tone(1000, 1000, 2 * RATE);
    run(filter, quiet);
    REQUIRE(level(quiet, 1000) == Catch::Approx(3981).margin(50));
}

TEST_CASE("The manual notch takes out its frequency only", "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();
    cfg.notch = RX_NOTCH_MANUAL;

    for (const int freq : { 300, 1000, 1750, 3000 }) {
        cfg.notchHz = (uint16_t)freq;
        REQUIRE(gainDb(cfg, freq) < -50);
        // Half a step of the setting beside it
        REQUIRE(gainDb(cfg, freq + (RX_NOTCH_HZ_STEP / 2)) < -15);
        REQUIRE(gainDb(cfg, freq + 50) == Catch::Approx(-3).margin(0.6));
        REQUIRE(gainDb(cfg, freq - 200) > -0.6);
        REQUIRE(gainDb(cfg, freq + 200) > -0.6);
    }
}

TEST_CASE("The automatic notch finds a tone", "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();
    cfg.notch = RX_NOTCH_AUTO;

    for (const double freq :
         { 312.0, 1000.0, 1024.7, 1750.0, 2688.0, 2990.0 }) {
        CAPTURE(freq);

        SECTION("Alone")
        {
            RxFilter filter;
            std::vector<int16_t> audio = tone(freq, 4000, 4 * RATE);
            filter.configure(cfg);
            run(filter, audio);
            REQUIRE(filter.notchFrequency() == Catch::Approx(freq).margin(2));
            REQUIRE(20 * log10(level(audio, freq) / 4000) < -25);
        }

        SECTION("Under louder speech")
        {
            RxFilter filter;
            std::vector<int16_t> audio = mix(tone(freq, 2000, 4 * RATE),
                                             speech(8000, 4 * RATE));
            filter.configure(cfg);
            run(filter, audio);
            REQUIRE(filter.notchFrequency() == Catch::Approx(freq).margin(8));
            REQUIRE(20 * log10(level(audio, freq) / 2000) < -15);
        }
    }
}

TEST_CASE("Speech and noise are no tone", "[rx_filter]")
{
    ToneFinder finder;

    SECTION("Speech")
    {
        const std::vector<int16_t> audio = speech(8000, 20 * RATE);
        for (size_t i = 0; i < audio.size(); i += BLOCK) {
            if (finder.update(audio.data() + i, BLOCK))
                REQUIRE(finder.frequency() == 0.0f);
        }
    }

    SECTION("Noise")
    {
        std::mt19937 random(2);
        std::normal_distribution<double> noise(0, 5000);
        for (size_t second = 0; second < 60; second++) {
            std::vector<int16_t> audio(RATE);
            for (int16_t &sample : audio)
                sample = (int16_t)noise(random);
            REQUIRE(finder.update(audio.data(), audio.size()));
            REQUIRE(finder.frequency() == 0.0f);
        }
    }

    SECTION("Silence")
    {
        const std::vector<int16_t> audio(RATE, 0);
        REQUIRE(finder.update(audio.data(), audio.size()));
        REQUIRE(finder.frequency() == 0.0f);
    }
}

TEST_CASE("The automatic notch goes when the tone does", "[rx_filter]")
{
    struct rxFilterConfig cfg = flat();
    cfg.notch = RX_NOTCH_AUTO;

    RxFilter filter;
    filter.configure(cfg);
    std::vector<int16_t> audio = tone(1000, 4000, 2 * RATE);
    run(filter, audio);
    REQUIRE(filter.notchFrequency() > 0.0f);

    audio = speech(8000, RATE);
    run(filter, audio);
    REQUIRE(filter.notchFrequency() > 0.0f); // A pause is not the end yet
    audio = speech(8000, RATE);
    run(filter, audio);
    REQUIRE(filter.notchFrequency() == 0.0f);

    SECTION("Or when it is switched off")
    {
        audio = tone(1000, 4000, 2 * RATE);
        run(filter, audio);
        filter.configure(flat());
        REQUIRE(filter.notchFrequency() == 0.0f);
    }
}

TEST_CASE("Filters are off by default, and only for received audio",
          "[rx_filter]")
{
    state.settings = default_settings;
    REQUIRE_FALSE(rxFilter_wanted(&state.settings));

    // Of a path that is not received audio
    state.settings.rxBass = 1;
    REQUIRE(rxFilter_wanted(&state.settings));
    REQUIRE(rxFilter_create(-1, false) == nullptr);
    rxFilter_process(nullptr, nullptr, 0);
    rxFilter_destroy(nullptr);

    const pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
    struct rxFilter *filter = rxFilter_create(path, false);
    REQUIRE(filter != nullptr);

    // A change is taken while audio plays
    std::vector<int16_t> audio = tone(1000, 4000, 2 * RATE);
    state.settings.rxNotch = RX_NOTCH_MANUAL;
    state.settings.rxNotchHz = 1000;
    for (size_t i = 0; i < audio.size(); i += BLOCK)
        rxFilter_process(filter, audio.data() + i, BLOCK);
    REQUIRE(level(audio, 1000) < 20);

    rxFilter_destroy(filter);
    audioPath_release(path);
    state.settings = default_settings;
}

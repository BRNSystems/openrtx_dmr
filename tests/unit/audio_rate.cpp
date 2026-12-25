/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

#include "core/audio_rate.h"

static constexpr double PI = 3.14159265358979323846;
static constexpr uint8_t OVERSAMPLE = 8; ///< As the MD-UV3x0.

/*
 * Run a tone of amplitude 10000 and frequency hz, sampled at inHz, through
 * a decimator; returns the amplitude of the output at the frequency the
 * tone shows at after sampling at outHz (hz folded into 0 to outHz / 2),
 * relative to the input. The first samples, the filter filling, are left
 * out.
 */
static double toneThrough(const uint32_t loopHz, const uint8_t oversample,
                          const double hz, size_t *outCount = nullptr)
{
    const double inHz = audioRate_inputHz(loopHz, oversample);
    struct audioDecimator *dec = audioDecimator_create(loopHz, oversample);
    REQUIRE(dec != nullptr);

    // The frequency the tone shows at in the output
    double seen = std::fmod(hz, (double)loopHz);
    if (seen > (loopHz / 2.0))
        seen = loopHz - seen;

    const size_t total = (size_t)(inHz * 0.25); // 250 ms
    std::vector<double> out;
    for (size_t n = 0; n < total; n++) {
        int16_t s = (int16_t)std::lround(
            10000.0 * std::sin(2.0 * PI * hz * (double)n / inHz));
        if (audioDecimator_step(dec, &s))
            out.push_back(s);
    }
    audioDecimator_destroy(dec);

    if (outCount != nullptr)
        *outCount = out.size();

    // Correlation with a sine and a cosine of the frequency seen
    double re = 0;
    double im = 0;
    size_t used = 0;
    for (size_t n = 16; n < out.size(); n++) {
        const double w = 2.0 * PI * seen * (double)n / (double)loopHz;
        re += out[n] * std::cos(w);
        im += out[n] * std::sin(w);
        used++;
    }

    return (2.0 * std::sqrt((re * re) + (im * im)) / (double)used) / 10000.0;
}

TEST_CASE("Audio rates and blocks", "[audio_rate]")
{
    REQUIRE(audioRate_supported(8000));
    REQUIRE(audioRate_supported(16000));
    REQUIRE_FALSE(audioRate_supported(0));
    REQUIRE_FALSE(audioRate_supported(11025));
    REQUIRE_FALSE(audioRate_supported(48000));

    // 20 ms, never more than the buffers hold
    REQUIRE(audioRate_block(8000) == 160);
    REQUIRE(audioRate_block(16000) == 320);
    REQUIRE(audioRate_block(16000) == AUDIO_BLOCK_SAMPLES_MAX);

    // The input stream keeps its rate where it can: 64 kHz for both
    REQUIRE(audioRate_inputHz(8000, 8) == 64000);
    REQUIRE(audioRate_inputHz(16000, 8) == 64000);
    REQUIRE(audioRate_inputHz(8000, 6) == 48000);
    REQUIRE(audioRate_inputHz(16000, 6) == 48000);
    // No oversampling: the input is the loop rate
    REQUIRE(audioRate_inputHz(8000, 1) == 8000);
    REQUIRE(audioRate_inputHz(16000, 1) == 16000);
}

TEST_CASE("Decimation gives one sample per ratio at both rates", "[audio_rate]")
{
    size_t count8 = 0;
    size_t count16 = 0;

    toneThrough(8000, OVERSAMPLE, 1000, &count8);
    toneThrough(16000, OVERSAMPLE, 1000, &count16);

    // 250 ms of each
    REQUIRE(count8 == 2000);
    REQUIRE(count16 == 4000);
}

TEST_CASE("Decimation passes the voice band", "[audio_rate]")
{
    // 8 kHz: the average of 8 droops 2.5 % at 1 kHz
    const double a8 = toneThrough(8000, OVERSAMPLE, 1000);
    REQUIRE(a8 > 0.95);
    REQUIRE(a8 < 1.01);

    // 16 kHz: a triangle of 7 taps, 5 % down at 1 kHz, 27 % at 5 kHz
    const double a16 = toneThrough(16000, OVERSAMPLE, 1000);
    REQUIRE(a16 > 0.93);
    REQUIRE(a16 < 1.01);
    const double a16hi = toneThrough(16000, OVERSAMPLE, 5000);
    REQUIRE(a16hi > 0.65);
    REQUIRE(a16hi < 0.80);
}

TEST_CASE("Decimation limits what folds back", "[audio_rate]")
{
    // The limits are those of the windows, not of a good filter: a tone
    // above the new Nyquist frequency comes back below it at most this
    // loud, relative to the input.
    //
    // 8 kHz, 20 kHz in: folds to 4 kHz, the average of 8 has 15 %
    REQUIRE(toneThrough(8000, OVERSAMPLE, 20000) < 0.20);
    // 16 kHz, 12 kHz in: folds to 4 kHz, the triangle has 10 %; the
    // plain average of 4 would let 32 % through
    REQUIRE(toneThrough(16000, OVERSAMPLE, 12000) < 0.15);
    // 16 kHz, 24 kHz in: folds to 8 kHz...
    REQUIRE(toneThrough(16000, OVERSAMPLE, 24000) < 0.20);
    // ...and the sampling frequency of the output itself is nulled
    REQUIRE(toneThrough(16000, OVERSAMPLE, 16000) < 0.01);
    REQUIRE(toneThrough(8000, OVERSAMPLE, 8000) < 0.01);
}

TEST_CASE("Decimation without oversampling passes through", "[audio_rate]")
{
    for (const uint32_t hz : { 8000u, 16000u }) {
        struct audioDecimator *dec = audioDecimator_create(hz, 1);
        REQUIRE(dec != nullptr);
        for (int16_t v : { 100, -2000, 32000, -32768, 0 }) {
            int16_t s = v;
            REQUIRE(audioDecimator_step(dec, &s));
            // 16 kHz at ratio 1 is a window of one tap
            REQUIRE(s == v);
        }
        audioDecimator_destroy(dec);
    }
}

TEST_CASE("Decimation by 2 of a 16 kHz recording for TX", "[audio_rate]")
{
    struct audioDecimator *dec = audioDecimator_createRatio(2, true);
    REQUIRE(dec != nullptr);

    // DC passes, a Nyquist tone (8 kHz at 16 kHz) is nulled
    std::vector<int16_t> out;
    for (int i = 0; i < 100; i++) {
        int16_t s = 5000;
        if (audioDecimator_step(dec, &s))
            out.push_back(s);
    }
    REQUIRE(out.size() == 50);
    REQUIRE(out.back() == 5000);

    out.clear();
    for (int i = 0; i < 100; i++) {
        int16_t s = (i % 2) ? 5000 : -5000;
        if (audioDecimator_step(dec, &s))
            out.push_back(s);
    }
    for (size_t i = 4; i < out.size(); i++)
        REQUIRE(std::abs(out[i]) <= 1);
    audioDecimator_destroy(dec);
}

TEST_CASE("Interpolation to the output rate", "[audio_rate]")
{
    SECTION("A ramp stays a ramp, at both factors")
    {
        for (const uint8_t steps : { (uint8_t)6, (uint8_t)3 }) {
            std::vector<int16_t> in(160);
            std::vector<int16_t> out(160 * steps);
            for (size_t i = 0; i < in.size(); i++)
                in[i] = (int16_t)((i + 1) * steps);

            const int16_t last = audioRate_interpolate(0, in.data(), in.size(),
                                                       steps, out.data());
            REQUIRE(last == in.back());
            for (size_t i = 0; i < out.size(); i++) {
                INFO("steps " << (int)steps << " sample " << i);
                REQUIRE(out[i] == (int16_t)(i + 1));
            }
        }
    }

    SECTION("Blocks join without a step")
    {
        // From 0, so the first steps rise to in1[0]
        int16_t in1[4] = { 600, 1200, 1800, 2400 };
        int16_t in2[4] = { 3000, 3600, 4200, 4800 };
        int16_t out[8 * 6];

        int16_t prev = audioRate_interpolate(0, in1, 4, 6, out);
        REQUIRE(prev == 2400);
        prev = audioRate_interpolate(prev, in2, 4, 6, out + 24);
        REQUIRE(prev == 4800);
        for (size_t i = 0; i < 48; i++)
            REQUIRE(out[i] == (int16_t)((i + 1) * 100));
    }

    SECTION("A tone keeps its amplitude below the voice band edge")
    {
        for (const uint32_t hz : { 8000u, 16000u }) {
            const uint8_t steps = (uint8_t)(AUDIO_OUT_HZ / hz);
            const size_t n = audioRate_block(hz);
            std::vector<int16_t> in(n), out(n * steps);
            for (size_t i = 0; i < n; i++)
                in[i] = (int16_t)std::lround(
                    10000.0 * std::sin(2.0 * PI * 1000.0 * (double)i / hz));
            audioRate_interpolate(0, in.data(), n, steps, out.data());

            double peak = 0;
            for (size_t i = n; i < out.size(); i++)
                peak = std::fmax(peak, std::fabs((double)out[i]));
            INFO("rate " << hz);
            REQUIRE(peak > 9900);
            REQUIRE(peak <= 10000);
        }
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "protocols/data/sstv.h"
#include "protocols/SSTV/Decoder.hpp"
#include "protocols/SSTV/Discriminator.hpp"

using namespace SSTV;

static constexpr uint32_t RATE = 24000;
static constexpr uint16_t WIDTH = 160;
static constexpr uint16_t HEIGHT = 128;
static constexpr double PI = 3.14159265358979323846;

/*
 * Test picture, as a function of the horizontal position u (0 to 1) and the
 * line: red ramps left to right, green top to bottom, blue in four bars.
 */
static void testPixel(const double u, const uint16_t line, const uint16_t lines,
                      uint8_t rgb[3])
{
    rgb[0] = static_cast<uint8_t>(255.0 * u);
    rgb[1] = static_cast<uint8_t>((255 * line) / lines);
    rgb[2] = ((static_cast<int>(u * 4.0) % 2) != 0) ? 255 : 0;
}

static uint32_t encoderPixel(void *ctx, uint16_t x, uint16_t y)
{
    (void)ctx;
    uint8_t rgb[3];
    testPixel((x + 0.5) / SSTV_WIDTH, y, SSTV_HEIGHT, rgb);
    return (static_cast<uint32_t>(rgb[0]) << 16)
         | (static_cast<uint32_t>(rgb[1]) << 8) | rgb[2];
}

/*
 * Phase-continuous tone writer on an absolute timeline, from the segment
 * lists of docs/specs/sstv-rx.md, written independently of Modes.cpp.
 */
struct ToneWriter {
    std::vector<int16_t> audio;
    double phase = 0.0;
    double timeNs = 0.0;

    void write(const double ms, double (*freqAt)(void *, double), void *arg)
    {
        const double start = timeNs;
        timeNs += ms * 1e6;
        const size_t end = static_cast<size_t>(timeNs * RATE / 1e9 + 0.5);
        while (audio.size() < end) {
            const double t = audio.size() * 1e9 / RATE;
            const double frac = (t - start) / (timeNs - start);
            phase += 2.0 * PI * freqAt(arg, frac) / RATE;
            audio.push_back(static_cast<int16_t>(12000.0 * std::sin(phase)));
        }
    }

    void tone(const double ms, const double hz)
    {
        write(
            ms, [](void *arg, double) { return *static_cast<double *>(arg); },
            const_cast<double *>(&hz));
    }

    // Scan of one channel: value(u) for u in 0..1
    template <typename F>
    void scan(const double ms, F value)
    {
        write(
            ms,
            [](void *arg, double frac) {
                const double v = (*static_cast<F *>(arg))(frac);
                return 1500.0 + v * 800.0 / 255.0;
            },
            &value);
    }

    void vis(const uint8_t code)
    {
        tone(300, 1900);
        tone(10, 1200);
        tone(300, 1900);
        tone(30, 1200);
        uint8_t ones = 0;
        for (uint8_t i = 0; i < 7; i++) {
            const bool bit = ((code >> i) & 1) != 0;
            ones += bit ? 1 : 0;
            tone(30, bit ? 1100 : 1300);
        }
        tone(30, ((ones & 1) != 0) ? 1100 : 1300);
        tone(30, 1200);
    }
};

// Barber, Appendix B, RGB to Y, R-Y, B-Y
static double toY(const uint8_t *c)
{
    return 16.0 + 0.003906 * (65.738 * c[0] + 129.057 * c[1] + 25.064 * c[2]);
}

static double toRy(const uint8_t *c)
{
    return 128.0 + 0.003906 * (112.439 * c[0] - 94.154 * c[1] - 18.285 * c[2]);
}

static double toBy(const uint8_t *c)
{
    return 128.0 + 0.003906 * (-37.945 * c[0] - 74.494 * c[1] + 112.439 * c[2]);
}

struct Picture {
    std::array<uint8_t, WIDTH * HEIGHT * 3> rgb = {};
    std::array<bool, HEIGHT> rowSeen = {};
    size_t rows = 0;
};

static void storeRow(void *ctx, uint16_t row, const uint8_t *rgb, size_t width)
{
    Picture *picture = static_cast<Picture *>(ctx);
    REQUIRE(row < HEIGHT);
    REQUIRE(width == WIDTH);
    for (size_t i = 0; i < width * 3; i++)
        picture->rgb[(row * WIDTH * 3) + i] = rgb[i];
    picture->rowSeen[row] = true;
    picture->rows++;
}

static void decodeAudio(const std::vector<int16_t> &audio, Decoder &decoder)
{
    Discriminator discriminator;
    int16_t frequency;
    for (const int16_t sample : audio) {
        if (discriminator.sample(sample, frequency))
            decoder.sample(frequency);
    }

    // Flush the decoder's delay with silence
    for (size_t i = 0; i < 8000; i++)
        decoder.sample(0);
}

// Mean absolute error against the test picture, over all rows and channels
static double meanError(const Picture &picture, const uint16_t lines)
{
    double sum = 0.0;
    for (uint16_t row = 0; row < HEIGHT; row++) {
        const uint16_t line =
            static_cast<uint16_t>((row * lines + HEIGHT - 1) / HEIGHT);
        for (uint16_t x = 0; x < WIDTH; x++) {
            uint8_t expected[3];
            testPixel((x + 0.5) / WIDTH, line, lines, expected);
            for (size_t c = 0; c < 3; c++) {
                const int got = picture.rgb[(row * WIDTH + x) * 3 + c];
                sum += std::abs(got - expected[c]);
            }
        }
    }

    return sum / (WIDTH * HEIGHT * 3.0);
}

static std::vector<int16_t> martinM1Audio(const uint32_t rate)
{
    struct sstv_encoder encoder;
    REQUIRE(sstv_encoder_init(&encoder, encoderPixel, nullptr, SSTV_WIDTH,
                              SSTV_HEIGHT, rate));
    std::vector<int16_t> audio;
    std::array<int16_t, 4096> block;
    size_t got;
    while ((got = sstv_encoder_generate(&encoder, block.data(), block.size()))
           > 0)
        audio.insert(audio.end(), block.begin(), block.begin() + got);

    return audio;
}

// Line of the test picture as a scan of one RGB component
static auto rgbScan(const uint16_t line, const uint16_t lines, const int c)
{
    return [line, lines, c](double u) {
        uint8_t rgb[3];
        testPixel(u, line, lines, rgb);
        return static_cast<double>(rgb[c]);
    };
}

static void requireComplete(const Picture &picture)
{
    REQUIRE(picture.rows == HEIGHT);
    for (const bool seen : picture.rowSeen)
        REQUIRE(seen);
}

TEST_CASE("SSTV discriminator measures pure tones", "[sstv][rx]")
{
    for (const double hz : { 1100.0, 1200.0, 1500.0, 1900.0, 2300.0 }) {
        ToneWriter writer;
        writer.tone(50, hz);
        Discriminator discriminator;
        int16_t frequency = 0;
        size_t outputs = 0;
        for (const int16_t sample : writer.audio) {
            if (discriminator.sample(sample, frequency)) {
                outputs++;
                if (outputs > 40)
                    REQUIRE(std::abs(frequency - hz) <= 8.0);
            }
        }
        REQUIRE(outputs == writer.audio.size() / 3);
    }
}

TEST_CASE("SSTV RX decodes our own Martin M1 encoder", "[sstv][rx]")
{
    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(martinM1Audio(RATE), decoder);

    REQUIRE(decoder.visCount() == 1);
    REQUIRE(decoder.lastVis() == 44);
    requireComplete(picture);
    REQUIRE(meanError(picture, 256) < 4.0);
}

TEST_CASE("SSTV RX re-times Martin M1 lines with a 0.1% clock offset",
          "[sstv][rx]")
{
    // Generated for a 0.1 % faster clock: each line is 0.45 ms longer
    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(martinM1Audio(RATE + RATE / 1000), decoder);

    requireComplete(picture);
    REQUIRE(meanError(picture, 256) < 4.0);
}

TEST_CASE("SSTV RX decodes Martin M1 in noise", "[sstv][rx]")
{
    std::vector<int16_t> audio = martinM1Audio(RATE);
    uint32_t seed = 1;
    for (int16_t &sample : audio) {
        // Uniform noise, 6 dB below the tone
        seed = seed * 1103515245U + 12345U;
        const int32_t noise = static_cast<int32_t>((seed >> 16) % 12001) - 6000;
        sample = static_cast<int16_t>(sample + noise);
    }

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(audio, decoder);

    requireComplete(picture);
    REQUIRE(meanError(picture, 256) < 10.0);
}

TEST_CASE("SSTV RX decodes Scottie S1", "[sstv][rx]")
{
    ToneWriter writer;
    writer.vis(60);
    writer.tone(9.0, 1200);
    for (uint16_t line = 0; line < 256; line++) {
        writer.tone(1.5, 1500);
        writer.scan(138.240, rgbScan(line, 256, 1));
        writer.tone(1.5, 1500);
        writer.scan(138.240, rgbScan(line, 256, 2));
        writer.tone(9.0, 1200);
        writer.tone(1.5, 1500);
        writer.scan(138.240, rgbScan(line, 256, 0));
    }

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(writer.audio, decoder);

    REQUIRE(decoder.lastVis() == 60);
    requireComplete(picture);
    REQUIRE(meanError(picture, 256) < 4.0);
}

TEST_CASE("SSTV RX decodes Robot 36", "[sstv][rx]")
{
    ToneWriter writer;
    writer.vis(8);
    for (uint16_t line = 0; line < 240; line++) {
        const uint16_t pair = line & ~1U;
        writer.tone(9.0, 1200);
        writer.tone(3.0, 1500);
        writer.scan(88.0, [line](double u) {
            uint8_t rgb[3];
            testPixel(u, line, 240, rgb);
            return toY(rgb);
        });
        const bool even = (line % 2) == 0;
        writer.tone(4.5, even ? 1500 : 2300);
        writer.tone(1.5, 1900);
        writer.scan(44.0, [pair, even](double u) {
            uint8_t a[3];
            uint8_t b[3];
            testPixel(u, pair, 240, a);
            testPixel(u, pair + 1, 240, b);
            return even ? (toRy(a) + toRy(b)) / 2.0 : (toBy(a) + toBy(b)) / 2.0;
        });
    }

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(writer.audio, decoder);

    REQUIRE(decoder.lastVis() == 8);
    requireComplete(picture);
    REQUIRE(meanError(picture, 240) < 5.0);
}

TEST_CASE("SSTV RX decodes PD 120", "[sstv][rx]")
{
    ToneWriter writer;
    writer.vis(95);
    for (uint16_t pair = 0; pair < 496; pair += 2) {
        auto luma = [](uint16_t line) {
            return [line](double u) {
                uint8_t rgb[3];
                testPixel(u, line, 496, rgb);
                return toY(rgb);
            };
        };
        auto chroma = [pair](double (*convert)(const uint8_t *)) {
            return [pair, convert](double u) {
                uint8_t a[3];
                uint8_t b[3];
                testPixel(u, pair, 496, a);
                testPixel(u, pair + 1, 496, b);
                return (convert(a) + convert(b)) / 2.0;
            };
        };
        writer.tone(20.0, 1200);
        writer.tone(2.080, 1500);
        writer.scan(121.6, luma(pair));
        writer.scan(121.6, chroma(toRy));
        writer.scan(121.6, chroma(toBy));
        writer.scan(121.6, luma(pair + 1));
    }

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(writer.audio, decoder);

    REQUIRE(decoder.lastVis() == 95);
    requireComplete(picture);
    REQUIRE(meanError(picture, 496) < 5.0);
}

TEST_CASE("SSTV RX reports an unsupported VIS code", "[sstv][rx]")
{
    ToneWriter writer;
    writer.vis(1);
    writer.tone(500, 1500);

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(writer.audio, decoder);

    REQUIRE(decoder.visCount() == 1);
    REQUIRE(decoder.lastVis() == 1);
    REQUIRE(decoder.mode() == nullptr);
    REQUIRE(picture.rows == 0);
}

TEST_CASE("SSTV RX ends a picture when the signal is lost", "[sstv][rx]")
{
    std::vector<int16_t> audio = martinM1Audio(RATE);
    audio.resize(audio.size() / 4);
    ToneWriter noise;
    noise.tone(20000, 1700);
    audio.insert(audio.end(), noise.audio.begin(), noise.audio.end());

    Picture picture;
    Decoder decoder(WIDTH, HEIGHT, storeRow, &picture);
    decodeAudio(audio, decoder);

    REQUIRE(decoder.mode() == nullptr);
    REQUIRE(picture.rows > 20);
    REQUIRE(picture.rows < 45);
}

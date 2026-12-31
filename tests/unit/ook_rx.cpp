/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/OokReader.hpp"
#include "protocols/data/ook.h"
#include "protocols/data/ook_decoders.h"
#include "protocols/data/ook_rx.h"

/*
 * The senders below are written from the descriptions named in the decoders,
 * not from the decoders.
 */

using Times = std::vector<int>;

static Times fromPulses(const struct ook_pulse *pulses, size_t count)
{
    Times t;
    for (size_t i = 0; i < count; i++) {
        const int time = static_cast<int>(pulses[i].duration_us);
        t.push_back(pulses[i].carrier_on ? time : -time);
    }
    return t;
}

static Times remote(enum ook_protocol protocol, uint32_t code, uint8_t argument,
                    uint8_t extra, uint32_t pulse)
{
    std::vector<struct ook_pulse> pulses(OOK_MAX_PULSES_PER_FRAME * 6);
    size_t count;
    REQUIRE(ook_encode(protocol, code, argument, extra, pulse, 6, pulses.data(),
                       pulses.size(), &count));
    return fromPulses(pulses.data(), count);
}

static std::string bitsOf(const std::string &hex)
{
    std::string bits;
    for (const char c : hex) {
        const int v = std::stoi(std::string(1, c), nullptr, 16);
        for (int b = 3; b >= 0; b--)
            bits += ((v >> b) & 1) ? '1' : '0';
    }
    return bits;
}

/* Lowest bit of each nibble first. */
static std::string littleBitsOf(const std::string &hex)
{
    std::string bits;
    for (const char c : hex) {
        const int v = std::stoi(std::string(1, c), nullptr, 16);
        for (int b = 0; b < 4; b++)
            bits += ((v >> b) & 1) ? '1' : '0';
    }
    return bits;
}

static Times markFrame(const std::string &bits, int zero, int one, int pause)
{
    Times t;
    for (const char b : bits) {
        t.push_back((b == '1') ? one : zero);
        t.push_back(-pause);
    }
    t.back() = -20000;
    return t;
}

static Times pauseFrames(const std::string &bits, int mark, int zero, int one,
                         int end, int repeats)
{
    Times t;
    for (int i = 0; i < repeats; i++) {
        for (const char b : bits) {
            t.push_back(mark);
            t.push_back((b == '1') ? -one : -zero);
        }
        t.push_back(mark);
        t.push_back(-end);
    }
    return t;
}

/* A 1 is a mark then a pause. */
static Times manchester(const std::string &bits, int half)
{
    Times t;
    for (const char b : bits) {
        for (int k = 0; k < 2; k++) {
            const bool on = (b == '1') == (k == 0);
            if (!t.empty() && ((t.back() > 0) == on))
                t.back() += on ? half : -half;
            else
                t.push_back(on ? half : -half);
        }
    }
    if (t.back() < 0)
        t.back() -= 11000;
    else
        t.push_back(-11000);
    return t;
}

static std::vector<struct ookMessage> collect(const Times &times)
{
    std::unique_ptr<struct ookCollector> c(new struct ookCollector());
    std::vector<struct ookMessage> heard;
    struct ookMessage m;
    uint32_t us = 0;

    for (int time : times) {
        time = std::max(time, -32000);
        us += abs(time);
        if (ookCollector_add(c.get(), time, us / 1000, &m) == OOK_FOUND_MESSAGE)
            heard.push_back(m);
    }
    if (ookCollector_add(c.get(), -32000, us / 1000, &m) == OOK_FOUND_MESSAGE)
        heard.push_back(m);

    return heard;
}

static std::string text(const struct ookMessage &m)
{
    char line[40];
    ookMessage_describe(&m, line, sizeof(line));
    return line;
}

/* What the discriminator of an FM receiver gives, 24 kHz. */
static std::vector<int16_t> receive(const Times &times, double cnrDb,
                                    double offset, unsigned seed)
{
    static constexpr int RATE = 192000;
    static constexpr int TAPS = 129;
    static constexpr double HALF_BAND = 8000;
    std::vector<float> on(RATE / 20, 0.0f);
    std::vector<double> h(TAPS);
    double total = 0;
    long at = 0;

    const size_t lead = on.size();
    for (const int t : times) {
        at += abs(t);
        on.resize(lead + at * RATE / 1000000, (t > 0) ? 1.0f : 0.0f);
    }
    on.resize(on.size() + RATE / 20, 0.0f);

    double power = 0;
    for (int i = 0; i < TAPS; i++) {
        const double x = i - TAPS / 2;
        const double w = 0.54 - 0.46 * cos(2 * M_PI * i / (TAPS - 1));
        h[i] = w
             * ((x == 0) ? 2 * HALF_BAND / RATE :
                           sin(2 * M_PI * HALF_BAND * x / RATE) / (M_PI * x));
        total += h[i];
    }
    for (double &x : h) {
        x /= total;
        power += x * x;
    }

    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss(0, 1);
    const double noise = pow(10, -cnrDb / 20) / sqrt(2 * power);
    std::vector<std::complex<double>> in(on.size());
    for (size_t i = 0; i < in.size(); i++)
        in[i] = static_cast<double>(on[i])
                  * std::polar(1.0, 2 * M_PI * offset * i / RATE)
              + noise * std::complex<double>(gauss(rng), gauss(rng));

    std::vector<int16_t> out;
    std::complex<double> before(1, 0);
    double sum = 0;
    for (size_t i = TAPS; i < in.size(); i++) {
        std::complex<double> y(0, 0);
        for (int k = 0; k < TAPS; k++)
            y += h[k] * in[i - k];
        sum += std::arg(y * std::conj(before)) * RATE / (2 * M_PI);
        before = y;
        if ((i % 8) == 7) {
            const double hz = sum / 8;
            out.push_back(std::max(-32000.0, std::min(32000.0, hz * 1.5)));
            sum = 0;
        }
    }
    return out;
}

static std::vector<struct ookMessage> listen(const std::vector<int16_t> &in)
{
    OokReader reader;
    int16_t times[240];
    Times all;

    for (size_t at = 0; at + 480 <= in.size(); at += 480) {
        const size_t n = reader.process(&in[at], 480, times, 240);
        all.insert(all.end(), times, times + n);
    }
    return collect(all);
}

TEST_CASE("Fixed codes OOK mode sends are read back", "[ook]")
{
    struct Case {
        enum ook_protocol protocol;
        uint32_t code;
        uint8_t argument;
        uint8_t extra;
        uint32_t pulse;
    };
    static const Case cases[] = {
        { OOK_PROTOCOL_EV1527, 0x9A345, 3, 0, 350 },
        { OOK_PROTOCOL_PT2262, 0x222102, 12, 0, 300 },
        { OOK_PROTOCOL_INTERTECHNO, 0x2ABCDEF, 5, 1, 260 },
        { OOK_PROTOCOL_MANCHESTER, 0x5A3C, 16, 0, 400 },
        { OOK_PROTOCOL_MANCHESTER, 0xA5C3, 16, 0, 400 },
        { OOK_PROTOCOL_RCSWITCH, 0x1234, 16, 1, 350 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 2, 650 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 3, 100 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 4, 380 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 5, 500 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 6, 450 },
        { OOK_PROTOCOL_RCSWITCH, 0xABCDEF, 24, 7, 150 },
    };

    for (const Case &c : cases) {
        const auto heard =
            collect(remote(c.protocol, c.code, c.argument, c.extra, c.pulse));

        CAPTURE(c.protocol, c.extra, c.code);
        REQUIRE(heard.size() >= 2);
        for (const struct ookMessage &m : heard) {
            REQUIRE(m.kind == OOK_KIND_REMOTE);
            REQUIRE(m.protocol == c.protocol);
            REQUIRE(m.id == c.code);
            REQUIRE(m.argument == c.argument);
            REQUIRE(m.extra == c.extra);
            REQUIRE(abs(static_cast<int>(m.pulse_us - c.pulse)) <= 5);
        }
    }
}

TEST_CASE("One frame of a fixed code is not enough", "[ook]")
{
    Times once = remote(OOK_PROTOCOL_EV1527, 0x9A345, 3, 0, 350);
    once.resize(100); // Two frames: the first has no pause before it
    REQUIRE(collect(once).empty());
    REQUIRE(collect(remote(OOK_PROTOCOL_EV1527, 0x9A345, 3, 0, 350)).size()
            > 0);
}

TEST_CASE("La Crosse TX3, examples of F6FBB", "[ook]")
{
    static const struct {
        const char *hex;
        const char *text;
    } cases[] = {
        { "0A00E73173D", "LaCrosse 7 23.1C" },
        { "0AECC60060C", "LaCrosse 66 60%" },
        { "0A044723727", "LaCrosse 22 22.3C" },
        { "0AE0F520525", "LaCrosse 7 52%" },
        { "0A084681683", "LaCrosse 42 18.1C" },
        { "0A00F709700", "LaCrosse 7 20.9C" },
    };

    for (const auto &c : cases) {
        const auto heard = collect(markFrame(bitsOf(c.hex), 1300, 500, 1050));
        CAPTURE(c.hex);
        REQUIRE(heard.size() == 1);
        REQUIRE(text(heard[0]) == c.text);
    }

    // Example 5, a digit E; and one bit wrong
    REQUIRE(collect(markFrame(bitsOf("0AE00E06703"), 1300, 500, 1050)).empty());
    REQUIRE(collect(markFrame(bitsOf("0A00E73174D"), 1300, 500, 1050)).empty());
}

TEST_CASE("WH2, example of the WH2C", "[ook]")
{
    const auto heard =
        collect(markFrame("11111111" + bitsOf("4950FA3D4E"), 1500, 500, 1000));
    REQUIRE(heard.size() == 1);
    REQUIRE(text(heard[0]) == "WH2 495 25.0C 61%");
    REQUIRE(
        collect(markFrame("11111111" + bitsOf("4950FA3D4F"), 1500, 500, 1000))
            .empty());
}

TEST_CASE("Oregon Scientific, examples of the THGR122NX", "[ook]")
{
    static const struct {
        const char *nibbles;
        const char *text;
    } cases[] = {
        { "1D20485C480882835", "Oregon 1D2085/4 -8.4C 28% bat!" },
        { "1D2016B1091073A14", "Oregon 1D206B/1 19.0C 37%" },
    };

    for (const auto &c : cases) {
        CAPTURE(c.nibbles);
        // Post-amble as the document has it: two nibbles without a meaning
        const std::string bits =
            littleBitsOf(std::string("A") + c.nibbles + "00");

        const auto v3 = collect(manchester(std::string(24, '1') + bits, 488));
        REQUIRE(v3.size() == 1);
        REQUIRE(text(v3[0]) == c.text);

        std::string doubled;
        for (const char b : std::string(16, '1') + bits)
            doubled += (b == '1') ? "01" : "10";
        const auto v2 = collect(manchester(doubled, 488));
        REQUIRE(v2.size() == 1);
        REQUIRE(text(v2[0]) == c.text);
    }

    std::string wrong = std::string(24, '1')
                      + littleBitsOf("A1D2016B1092073A1400");
    REQUIRE(collect(manchester(wrong, 488)).empty());
}

TEST_CASE("Sensors with bits in the pauses", "[ook]")
{
    SECTION("SL-109H, example of the document")
    {
        const std::string bits = bitsOf("6") + "00" + bitsOf("560C102C");
        // It prints 560C142C, but the values it reads from that, and the
        // checksum 6, are those of 560C102C
        const auto heard = collect(pauseFrames(bits, 500, 2000, 4000, 9000, 4));
        REQUIRE(heard.size() == 3);
        REQUIRE(text(heard[0]) == "SL-109H 2C/1 19.3C 56%");
    }

    SECTION("AcuRite 0964TX, example of the document")
    {
        const auto heard = collect(
            pauseFrames(littleBitsOf("8602EF020"), 500, 2000, 4000, 9000, 4));
        REQUIRE(heard.size() == 3);
        REQUIRE(text(heard[0]) == "AcuRite 18/1 -3.0C 20%");
    }

    SECTION("Nexus, from its description")
    {
        // ID 0x2A5, channel bits 01, 21.7 degrees, 1111, 43 %
        const std::string bits = "1010100101"
                                 "01"
                                 "000011011001"
                                 "1111"
                                 "00101011";
        const auto heard = collect(pauseFrames(bits, 470, 990, 1980, 3900, 12));
        REQUIRE(heard.size() == 11);
        REQUIRE(text(heard[0]) == "Nexus 2A5/2 21.7C 43%");
        REQUIRE(collect(pauseFrames(bits, 470, 990, 1980, 3900, 1)).empty());
    }
}

/* The sequence as the document prints it. */
static const uint8_t SEQUENCE[] = {
    0x3e, 0x1f, 0x97, 0xd3, 0xf1, 0xe0, 0x70, 0x38, 0x1c, 0x0e,
    0x07, 0x9b, 0xd5, 0xf2, 0x79, 0xa4, 0x52, 0x29, 0x8c, 0x46,
    0x23, 0x89, 0xdc, 0x6e, 0x37, 0x83, 0xd9, 0xf4, 0x7a, 0x3d,
    0x86, 0x43, 0xb9, 0xc4, 0x62, 0x31, 0x80, 0x40, 0x20, 0x10,
};

static std::string withHash(const std::string &bits, size_t skip, uint8_t hash)
{
    for (size_t i = 0; i < bits.size(); i++)
        if (bits[i] == '1')
            hash ^= SEQUENCE[skip + i];
    char hex[3];
    snprintf(hex, sizeof(hex), "%02X", hash);
    return bits + bitsOf(hex);
}

TEST_CASE("Sensors with a sequence hash", "[ook]")
{
    SECTION("F007TH, three frames in a row")
    {
        // 72.5 degrees F (1125), channel bits 2, humidity 41 %
        const std::string frame = "1111111111101"
                                + withHash(bitsOf("45B72465"
                                                  "29"),
                                           0, 0x64);
        const auto heard = collect(manchester(frame + frame + frame, 488));
        REQUIRE(heard.size() == 1);
        REQUIRE(text(heard[0]) == "F007TH B7/3 22.5C 41%");
    }

    SECTION("AcuRite 00606TX")
    {
        const std::string frame = withHash(bitsOf("5C8100"), 4, 0);
        const auto heard =
            collect(pauseFrames(frame, 500, 2000, 4000, 9000, 4));
        REQUIRE(heard.size() == 3);
        REQUIRE(text(heard[0]) == "AcuRite 5C 25.6C");
    }
}

TEST_CASE("AcuRite 00592TXR", "[ook]")
{
    // Channel A, 45 %, 21.3 degrees: 1213 is 9 * 128 + 61
    uint8_t b[7] = { 0xE0, 0xAB, 0x44, 0x2D, 0x09, 0xBD, 0 };
    std::string bits;
    for (int i = 0; i < 6; i++)
        b[6] += b[i];
    for (const uint8_t byte : b)
        for (int k = 7; k >= 0; k--)
            bits += ((byte >> k) & 1) ? '1' : '0';
    bits += '0';

    Times t = { 610, -610, 610, -610, 610, -610, 610, -610 };
    for (const char bit : bits) {
        const int mark = (bit == '1') ? 405 : 214;
        t.push_back(mark);
        t.push_back(mark - 620);
    }
    t.back() = -20000;

    const auto heard = collect(t);
    REQUIRE(heard.size() == 1);
    REQUIRE(text(heard[0]) == "AcuRite AB/1 21.3C 45%");
}

TEST_CASE("Rolling codes show their kind only", "[ook]")
{
    std::mt19937 rng(5);
    Times t;

    // HCS301: preamble, header of 10 units, 66 bits of 3 units, guard time
    for (int frame = 0; frame < 3; frame++) {
        for (int i = 0; i < 12; i++) {
            t.push_back(400);
            t.push_back(-400);
        }
        t.back() = -4000;
        for (int i = 0; i < 66; i++) {
            const bool one = (rng() & 1) != 0;
            t.push_back(one ? 400 : 800);
            t.push_back(one ? -800 : -400);
        }
        t.back() = -16000;
    }

    const auto heard = collect(t);
    REQUIRE(heard.size() >= 2);
    for (const struct ookMessage &m : heard) {
        struct ookMessage bare = {};
        bare.kind = OOK_KIND_ROLLING;
        bare.humidity = OOK_NO_HUMIDITY;
        REQUIRE(memcmp(&m, &bare, sizeof(m)) == 0);
        REQUIRE(text(m) == "Rolling code");
    }
}

TEST_CASE("Codes are read through an FM receiver", "[ook][reader]")
{
    static const struct {
        uint32_t pulse;
        double cnr;
        double offset;
    } cases[] = {
        { 500, 20, 0 }, { 500, 20, 3000 }, { 500, 20, -5000 },
        { 350, 20, 0 }, { 350, 20, 3000 }, { 350, 30, -5000 },
    };

    for (const auto &c : cases) {
        CAPTURE(c.pulse, c.cnr, c.offset);
        Times t = remote(OOK_PROTOCOL_EV1527, 0x9A345, 3, 0, c.pulse);
        const Times again = t;
        t.insert(t.end(), again.begin(), again.end());
        const auto heard = listen(receive(t, c.cnr, c.offset, 1));

        REQUIRE(heard.size() > 0);
        for (const struct ookMessage &m : heard) {
            REQUIRE(m.protocol == OOK_PROTOCOL_EV1527);
            REQUIRE(m.id == 0x9A345);
            REQUIRE(m.argument == 3);
        }
    }
}

TEST_CASE("Noise is no device", "[ook][reader]")
{
    const Times silence(100, -200000);
    REQUIRE(listen(receive(silence, 0, 0, 2)).empty());
}

TEST_CASE("An unknown frame has to come twice", "[ook]")
{
    std::unique_ptr<struct ookCollector> c(new struct ookCollector());
    struct ookMessage m;
    std::mt19937 rng(7);
    Times frame;
    for (int i = 0; i < 30; i++) {
        frame.push_back(((rng() & 1) != 0) ? 250 : 750);
        frame.push_back(-750);
    }
    frame.back() = -9000;

    int found = 0;
    for (int repeat = 0; repeat < 4; repeat++) {
        // The second one is damaged
        for (size_t i = 0; i < frame.size(); i++) {
            const bool damaged = (repeat == 1) && (i == 20);
            found += ookCollector_add(c.get(), damaged ? 1500 : frame[i], 0, &m)
                  == OOK_FOUND_FRAME;
        }
    }
    // A pause is looked at with the mark after it: the fourth is not yet
    REQUIRE(found == 0);
    REQUIRE(ookCollector_add(c.get(), 750, 0, &m) == OOK_FOUND_FRAME);

    const struct ookTrain train = ookCollector_frame(c.get());
    REQUIRE(train.count == frame.size());
    REQUIRE(train.times[0] == frame[0]);
}

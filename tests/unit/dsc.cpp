/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/DscDecoder.hpp"
#include "protocols/data/dsc.h"
#include "signal_file.hpp"

using Symbols = std::vector<uint8_t>;

static const Symbols SELF = { 0, 1, 23, 45, 60 };  // 000123456
static const Symbols OTHER = { 0, 6, 54, 32, 10 }; // 000654321
static const Symbols WHERE = { 5, 0, 50, 14, 25 }; // 50 05N 014 25E

static Symbols join(const std::vector<Symbols> &parts)
{
    Symbols all;
    for (const Symbols &part : parts)
        all.insert(all.end(), part.begin(), part.end());
    return all;
}

/// Format to end: a distress alert, sinking.
static Symbols alert()
{
    return join({ { 112 }, SELF, { 105 }, WHERE, { 12, 34, 100, 127 } });
}

/*
 * The bits of a symbol as ITU-R M.493-16 1.1.1 says, Y a 1.
 */
static uint16_t encode(const uint8_t symbol)
{
    uint16_t bits = 0;
    for (int i = 0; i < 7; i++)
        bits = (bits << 1) | ((symbol >> i) & 1);
    return (bits << 3) | (7 - __builtin_popcount(symbol));
}

static uint16_t letters(const std::string &text)
{
    uint16_t bits = 0;
    for (const char c : text)
        bits = (bits << 1) | ((c == 'Y') ? 1 : 0);
    return bits;
}

/*
 * All symbols on the air of a call.
 */
static Symbols sequence(const Symbols &call)
{
    uint8_t check = 0;
    for (const uint8_t symbol : call)
        check ^= symbol;
    const Symbols info = join({ { call[0] }, call, { check } });
    const Symbols first = join({ { 125, 125, 125, 125, 125, 125 },
                                 info,
                                 { call.back(), call.back() } });
    const Symbols second =
        join({ { 111, 110, 109, 108, 107, 106, 105, 104 }, info });

    Symbols all;
    for (size_t i = 0; i < first.size(); i++) {
        all.push_back(first[i]);
        all.push_back(second[i]);
    }
    return all;
}

struct Channel {
    float noise = 0.0f;    ///< Standard deviation, the tones have 5000.
    float shift = 0.0f;    ///< Of both tones, Hz.
    float clock = 1.0f;    ///< Length of a bit.
    float highTone = 1.0f; ///< Level of 2100 Hz against 1300 Hz.
};

/*
 * Audio of symbols between noise.
 */
static std::vector<int16_t> audio(const Symbols &symbols,
                                  const Channel &channel)
{
    std::mt19937 rng(156525);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    std::vector<bool> bits;
    for (int i = 0; i < 20; i++)
        bits.push_back(i % 2);
    for (const uint8_t symbol : symbols) {
        const uint16_t word = encode(symbol);
        for (int i = 9; i >= 0; i--)
            bits.push_back((word >> i) & 1);
    }

    std::vector<int16_t> out;
    double phase = 0.0;
    const double bitLength = 8000.0 / 1200.0 * channel.clock;
    const size_t length = static_cast<size_t>(bits.size() * bitLength);
    for (size_t n = 0; n < (length + 4000); n++) {
        float value = channel.noise * normal(rng);
        if ((n >= 2000) && ((n - 2000) < length)) {
            const bool y = bits[static_cast<size_t>((n - 2000) / bitLength)];
            phase += 2.0 * M_PI * ((y ? 1300.0 : 2100.0) + channel.shift)
                   / 8000.0;
            value += 5000.0f * sin(phase) * (y ? 1.0f : channel.highTone);
        }
        out.push_back(static_cast<int16_t>(value));
    }

    return out;
}

static std::vector<struct dscCall> receive(const std::vector<int16_t> &samples,
                                           const bool dsc = true,
                                           const bool atis = true)
{
    static constexpr size_t BLOCK = 160;
    auto decoder = std::make_unique<DscDecoder>(dsc, atis);
    std::vector<struct dscCall> heard;

    REQUIRE(sizeof(DscDecoder) < 600);
    for (size_t pos = 0; (pos + BLOCK) <= samples.size(); pos += BLOCK) {
        if (decoder->update(&samples[pos], BLOCK))
            heard.push_back(decoder->call());
    }

    return heard;
}

static std::string describe(const struct dscCall &call)
{
    char text[68];
    dsc_describe(&call, text, sizeof(text));
    return text;
}

static std::string describe(const Symbols &symbols)
{
    struct dscCall call;
    REQUIRE(dsc_parse(symbols.data(), symbols.size(), &call) == 0);
    return describe(call);
}

TEST_CASE("DSC symbols as in the table", "[dsc]")
{
    // ITU-R M.493-16, table A1-1
    REQUIRE(dsc_symbol(letters("BBBBBBBYYY")) == 0);
    REQUIRE(dsc_symbol(letters("YBBBBBBYYB")) == 1);
    REQUIRE(dsc_symbol(letters("YYBYBYBBYY")) == 43);
    REQUIRE(dsc_symbol(letters("BYYBYBYBYY")) == 86);
    REQUIRE(dsc_symbol(letters("BBBBYYYYBB")) == 112);
    REQUIRE(dsc_symbol(letters("YYYYYYYBBB")) == 127);

    for (int symbol = 0; symbol < 128; symbol++) {
        const uint16_t bits = encode(symbol);
        REQUIRE(dsc_symbol(bits) == symbol);
        for (int i = 0; i < 10; i++)
            REQUIRE(dsc_symbol(bits ^ (1 << i)) == DSC_SYMBOL_BAD);
    }
}

TEST_CASE("DSC calls read and described", "[dsc]")
{
    struct dscCall call;
    const Symbols distress = alert();

    REQUIRE(dsc_parse(distress.data(), distress.size(), &call) == 0);
    REQUIRE(std::string(call.self) == "000123456");
    REQUIRE(call.nature == 105);
    REQUIRE(call.hasPosition);
    REQUIRE(call.latitude == 50083333);
    REQUIRE(call.longitude == 14416667);
    REQUIRE(dsc_isDistress(&call));
    REQUIRE(describe(call) == "Distress: sinking 50 05N 014 25E 12:34 UTC");

    const Symbols more = { 101, 35, 40, 10, 5, 59, 88, 88, 100 };
    REQUIRE(describe(join({ { 112 }, SELF, more, { 127 } }))
            == "Distress: flooding 54 01S 005 59W");
    REQUIRE(
        describe(join(
            { { 112 }, SELF, { 107, 99, 99, 99, 99, 99, 88, 88, 100, 127 } }))
        == "Distress: undesignated no position");

    // Table A1-4.2: an acknowledgement and a self-cancel
    const Symbols rest = { 100, 5, 0, 50, 14, 25, 12, 34, 100, 127 };
    REQUIRE(describe(join({ { 116, 112 }, OTHER, { 110 }, SELF, rest }))
            == "Distress ack: 000123456 fire, explosion 50 05N 014 25E "
               "12:34 UTC");
    REQUIRE(describe(join({ { 116, 112 }, SELF, { 110 }, SELF, rest }))
                .find("Distress cancelled: 000123456")
            == 0);
    // Table A1-4.3: relays to a station and to an area
    REQUIRE(
        describe(join({ { 120 }, SELF, { 112 }, OTHER, { 112 }, SELF, rest }))
            .find("Distress relay: 000123456 fire")
        == 0);
    REQUIRE(
        describe(
            join({ { 102, 5, 0, 1, 40, 50, 112 }, OTHER, { 112 }, SELF, rest }))
            .find("Distress relay: 000123456 fire")
        == 0);

    // Tables A1-4.5 and 4.7
    REQUIRE(describe(join({ { 116, 110 },
                            SELF,
                            { 100, 126, 90, 0, 16, 126, 126, 126, 127 } }))
            == "Urgency to all: channel 16");
    REQUIRE(describe(join({ { 120 },
                            OTHER,
                            { 108 },
                            SELF,
                            { 118, 126, 126, 126, 126, 126, 126, 126, 122 } }))
            == "Safety to 000654321: test, answer");
    REQUIRE(describe(join({ { 120 },
                            OTHER,
                            { 108 },
                            SELF,
                            { 121, 126 },
                            WHERE,
                            { 126, 12, 34, 122 } }))
            == "Safety to 000654321: position, answer 50 05N 014 25E "
               "12:34 UTC");
    REQUIRE(describe(join({ { 114 },
                            OTHER,
                            { 100 },
                            SELF,
                            { 100, 126, 90, 10, 72, 126, 126, 126, 127 } }))
            == "Routine to 000654321: channel 72");
}

TEST_CASE("DSC calls that are none", "[dsc]")
{
    struct dscCall call;
    const Symbols good = alert();

    for (size_t length = 0; length < good.size(); length++) {
        Symbols cut(good.begin(), good.begin() + length);
        cut.push_back(127);
        if (cut.size() != good.size())
            REQUIRE(dsc_parse(cut.data(), cut.size(), &call) == -EBADMSG);
    }

    // Any symbols at all: no crash, and text that ends
    std::mt19937 rng(70);
    for (int i = 0; i < 200000; i++) {
        Symbols any(rng() % DSC_CALL_MAX);
        for (uint8_t &symbol : any)
            symbol = rng() % 128;
        static const uint8_t formats[] = { 102, 112, 114, 116, 120, 121 };
        if (!any.empty())
            any[0] = formats[rng() % 6];
        if (dsc_parse(any.data(), any.size(), &call) == 0)
            REQUIRE(describe(call).size() < 68);
    }
}

TEST_CASE("DSC copies make up for each other", "[dsc]")
{
    const Symbols call = alert();
    uint8_t check = 0;
    for (const uint8_t symbol : call)
        check ^= symbol;
    const Symbols copy = join({ { call[0] }, call, { check } });
    Symbols out(copy.size());

    Symbols first = copy;
    Symbols second = copy;
    for (size_t i = 0; i < copy.size(); i++)
        ((i % 2) ? first : second)[i] = DSC_SYMBOL_BAD;
    REQUIRE(dsc_assemble(first.data(), second.data(), copy.size(), out.data())
            == (int)call.size());
    REQUIRE(std::equal(call.begin(), call.end(), out.begin()));

    // Valid and wrong: the error check tells
    first = copy;
    first[4] = 77;
    REQUIRE(dsc_assemble(first.data(), copy.data(), copy.size(), out.data())
            == (int)call.size());
    REQUIRE(out[3] == call[3]);
    REQUIRE(dsc_assemble(first.data(), first.data(), copy.size(), out.data())
            == -EBADMSG);

    REQUIRE(dsc_assemble(copy.data(), copy.data(), copy.size() - 1, out.data())
            == -EAGAIN);
}

TEST_CASE("ATIS example of the standard", "[dsc][atis]")
{
    // ETSI EN 300 698, annex C: call sign PC8075, error check 110
    const Symbols call = { 121, 92, 44, 3, 80, 75, 127 };
    const Symbols sent = sequence(call);
    REQUIRE(sent[28] == 110);

    const auto heard = receive(audio(sent, {}));
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].format == DSC_FORMAT_ATIS);
    REQUIRE(std::string(heard[0].self) == "9244038075");

    REQUIRE(receive(audio(sent, {}), true, false).empty());
}

TEST_CASE("DSC received from audio", "[dsc]")
{
    const Symbols sent = sequence(alert());
    std::vector<Channel> channels(1);
    channels.push_back({ 2000.0f, 0.0f, 1.0f, 1.0f });
    channels.push_back({ 500.0f, 60.0f, 1.0f, 1.0f });
    channels.push_back({ 500.0f, -60.0f, 1.0f, 1.0f });
    channels.push_back({ 500.0f, 0.0f, 1.003f, 1.0f });
    channels.push_back({ 500.0f, 0.0f, 0.997f, 1.0f });
    channels.push_back({ 500.0f, 0.0f, 1.0f, 0.5f });
    channels.push_back({ 500.0f, 0.0f, 1.0f, 2.0f });

    for (const Channel &channel : channels) {
        const auto heard = receive(audio(sent, channel));
        INFO(channel.noise << " " << channel.shift << " " << channel.clock
                           << " " << channel.highTone);
        REQUIRE(heard.size() == 1);
        REQUIRE(std::string(heard[0].self) == "000123456");
        REQUIRE(heard[0].latitude == 50083333);
    }

    REQUIRE(receive(audio(sent, {}), false, true).empty());
}

TEST_CASE("DSC repeated alert shown once", "[dsc]")
{
    const Symbols once = sequence(alert());
    REQUIRE(receive(audio(join({ once, once, once }), {})).size() == 1);

    // The first one lost
    Symbols broken = once;
    for (size_t i = 0; i < 30; i++)
        broken[i] ^= 0x55;
    REQUIRE(receive(audio(join({ broken, once }), {})).size() == 1);
}

TEST_CASE("DSC of the generator", "[dsc][signals]")
{
    auto heard = receive(readSignal("dsc_distress.wav"));
    REQUIRE(heard.size() == 1);
    REQUIRE(describe(heard[0]) == "Distress: sinking 50 05N 014 25E 12:34 UTC");

    heard = receive(readSignal("dsc_test.wav"));
    REQUIRE(heard.size() == 1);
    REQUIRE(describe(heard[0]) == "Safety to 000654321: test");

    heard = receive(readSignal("atis.wav"));
    REQUIRE(heard.size() == 1);
    REQUIRE(std::string(heard[0].self) == "9000031234");
}

TEST_CASE("DSC false alarms", "[dsc]")
{
    // Twenty minutes of noise, and tones that wander like speech
    std::mt19937 rng(121);
    std::normal_distribution<float> normal(0.0f, 3000.0f);
    std::vector<int16_t> samples;
    double phase = 0.0;
    double tone = 1700.0;
    for (size_t i = 0; i < (20 * 60 * 8000); i++) {
        double value = normal(rng);
        if ((i / 80000) % 2) {
            if ((i % 53) == 0)
                tone = 1000.0 + (rng() % 1500);
            phase += 2.0 * M_PI * tone / 8000.0;
            value = (value / 6.0) + (6000.0 * sin(phase));
        }
        samples.push_back(static_cast<int16_t>(value));
    }
    REQUIRE(receive(samples).empty());
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "protocols/NXDN/Demodulator.hpp"
#include "protocols/NXDN/FrameDecoder.hpp"
#include "protocols/NXDN/FrameEncoder.hpp"
#include "protocols/NXDN/Shaper.hpp"

using namespace NXDN;

static constexpr size_t VOICE_FRAMES = 12;
static constexpr float UNITS_PER_HZ = 2.0f; // Of the discriminator

/*
 * What a signal goes through.
 */
struct channel {
    float noise = 0.0f;    ///< Standard deviation, Hz.
    float offset = 0.0f;   ///< Hz.
    float clock = 1.0f;    ///< Samples taken per sample sent.
    bool inverted = false; ///< Polarity.
};

/*
 * What came out.
 */
struct result {
    std::vector<ambe_t> voice;
    Call call = {};
    uint8_t ran = 0;
    size_t calls = 0;
    size_t ends = 0;
};

/*
 * Tone of 1031 Hz, 7.2.1.1 of TS 1-A.
 */
static constexpr ambe_t TONE = {
    0xCE, 0xA8, 0xFE, 0x83, 0xAC, 0xC4, 0x58, 0x20, 0x0A,
};

static std::vector<ambe_t> randomVoice()
{
    std::mt19937 rng(7);
    std::vector<ambe_t> voice(4 * VOICE_FRAMES);
    for (auto &ambe : voice) {
        for (auto &byte : ambe)
            byte = rng() & 0xFF;
    }
    return voice;
}

/*
 * Frequency at 48 kHz of a call.
 */
static std::vector<float> transmission(const FrameEncoder::Config &config,
                                       const std::vector<ambe_t> &voice)
{
    FrameEncoder encoder;
    Shaper shaper(config.rate);
    std::vector<float> out(4000, 0.0f);
    frame_t frame;

    auto send = [&](const int8_t symbol) {
        shaper.input(symbol);
        for (size_t i = 0; i < shaper.samplesPerSymbol(); i++)
            out.push_back(shaper.output());
    };
    auto sendFrame = [&]() {
        for (int8_t symbol : frame)
            send(symbol);
    };

    for (size_t i = 0; i < 48; i++)
        send(((i % 4) < 2) ? 3 : -3);

    encoder.start(config);
    encoder.encodeHeader(frame);
    sendFrame();
    for (size_t i = 0; i < voice.size();) {
        std::array<ambe_t, 4> four = {};
        if (encoder.wantsVoice()) {
            for (auto &ambe : four)
                ambe = voice[i++];
        }
        encoder.encodeNext(frame, four);
        sendFrame();
    }
    encoder.encodeEnd(frame);
    sendFrame();
    for (size_t i = 0; i < 40; i++)
        send(0);
    return out;
}

static result receive(const std::vector<float> &hz, const Rate rate,
                      const channel &path, const uint8_t ran = 0)
{
    std::mt19937 rng(42);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    Demodulator demod(rate);
    FrameDecoder decoder;
    result out;

    for (float at = 0.3f; at < (hz.size() - 1); at += 2.0f * path.clock) {
        const size_t i = static_cast<size_t>(at);
        float value = hz[i] + ((at - i) * (hz[i + 1] - hz[i])) + path.offset;
        value += path.noise * gauss(rng);
        if (path.inverted)
            value = -value;
        if (demod.sample(static_cast<int16_t>(value * UNITS_PER_HZ)) == false)
            continue;

        const FrameDecoder::Event event = decoder.decode(demod.frame(), ran);
        if (event == FrameDecoder::Event::END)
            out.ends++;
        if (event != FrameDecoder::Event::CALL)
            continue;
        out.calls++;
        out.call = decoder.call();
        out.ran = decoder.ran();
        for (size_t j = 0; j < decoder.voices(); j++) {
            ambe_t ambe;
            decoder.voice(j, ambe);
            out.voice.push_back(ambe);
        }
    }

    return out;
}

static FrameEncoder::Config testCall(const Rate rate)
{
    return { .source = 1234,
             .destination = 100,
             .ran = 5,
             .rate = rate,
             .individual = false };
}

static void checkClean(const channel &path)
{
    const std::vector<ambe_t> voice = randomVoice();

    for (Rate rate : { Rate::BPS_4800, Rate::BPS_9600 }) {
        const result got = receive(transmission(testCall(rate), voice), rate,
                                   path);
        REQUIRE(got.voice == voice);
        REQUIRE(got.ends == 1);
        REQUIRE(got.ran == 5);
        REQUIRE(got.call.source == 1234);
        REQUIRE(got.call.destination == 100);
        REQUIRE(got.call.type == CallType::GROUP);
        REQUIRE(got.call.cipher == Cipher::NONE);
        REQUIRE(got.call.emergency == false);
    }
}

TEST_CASE("NXDN scrambler sequence", "[nxdn]")
{
    // From the register of table 4.6-1 stepped by hand
    std::array<int8_t, FRAME_SYMBOLS> symbols;
    symbols.fill(1);
    Coding::scramble(symbols);

    static constexpr std::array<int8_t, 9> FIRST = {
        1, 1, -1, 1, 1, -1, -1, -1, 1,
    };
    for (size_t i = 0; i < FSW_SYMBOLS; i++)
        REQUIRE(symbols[i] == 1);
    for (size_t i = 0; i < FIRST.size(); i++)
        REQUIRE(symbols[FSW_SYMBOLS + i] == FIRST[i]);

    Coding::scramble(symbols);
    for (int8_t symbol : symbols)
        REQUIRE(symbol == 1);
}

/*
 * Frames as hex, two bits a symbol, that scripts/dv_test.py makes of the
 * standard without this code: 1234 calls group 100, RAN 1, TONE as voice.
 */
static const char *const REFERENCE[] = {
    // 4800 bit/s, header
    "CDF59DD7D63C2B42E2A8A2A1C2B024081A608EB0A309A6EC"
    "F71A3A0E0BD940B80682B068A6388B21A6E6F5981A2689F3",
    // 4800 bit/s, first voice
    "CDF59D5DFCFA0A6E8A2356E84CAADE8B26E4F28288C68A74"
    "29A4ECD00822CEA2FC018CECDA0AA0EE8A7E2B26CCF88A08",
    // 9600 bit/s, second
    "CDF59D57FD79FF26F1B296C1C2A0240C1A698AB2E208A6AC"
    "971A2A0E0BDB40A80686B061A23ACA20A6A695980A2689F1",
    // 4800 bit/s, end
    "CDF59DD7D63C2B42E2A8A2A1821064081A688CB0A288A66C"
    "E722220C0EDB00184682B060A4388AA0A666E5A002248CF1",
};

static std::string hexFrame(const frame_t &frame)
{
    std::string text;
    for (size_t i = 0; i < frame.size(); i += 2) {
        int digit = 0;
        for (size_t j = 0; j < 2; j++)
            digit = (digit << 2) | ((frame[i + j] < 0) ? 2 : 0)
                  | ((std::abs(frame[i + j]) == 3) ? 1 : 0);
        text += "0123456789ABCDEF"[digit];
    }
    return text;
}

TEST_CASE("NXDN frames equal those of the independent generator", "[nxdn]")
{
    std::array<ambe_t, 4> voice;
    voice.fill(TONE);
    FrameEncoder::Config config = testCall(Rate::BPS_4800);
    config.ran = 1;
    FrameEncoder encoder;
    frame_t frame;

    encoder.start(config);
    encoder.encodeHeader(frame);
    REQUIRE(hexFrame(frame) == REFERENCE[0]);
    encoder.encodeNext(frame, voice);
    REQUIRE(hexFrame(frame) == REFERENCE[1]);
    encoder.encodeEnd(frame);
    REQUIRE(hexFrame(frame) == REFERENCE[3]);

    config.rate = Rate::BPS_9600;
    encoder.start(config);
    encoder.encodeNext(frame, voice);
    encoder.encodeNext(frame, voice);
    REQUIRE(hexFrame(frame) == REFERENCE[2]);
}

TEST_CASE("NXDN call through the modem", "[nxdn]")
{
    checkClean({});
}

TEST_CASE("NXDN call with a frequency error of 1 kHz", "[nxdn]")
{
    checkClean({ .noise = 0.0f, .offset = 1000.0f });
    checkClean({ .noise = 0.0f, .offset = -1000.0f });
}

TEST_CASE("NXDN call with a clock error of 20 ppm", "[nxdn]")
{
    checkClean({ .noise = 0.0f, .offset = 0.0f, .clock = 1.00002f });
    checkClean({ .noise = 0.0f, .offset = 0.0f, .clock = 0.99998f });
}

TEST_CASE("NXDN call with inverted polarity", "[nxdn]")
{
    checkClean(
        { .noise = 0.0f, .offset = 300.0f, .clock = 1.0f, .inverted = true });
}

TEST_CASE("NXDN call in noise", "[nxdn]")
{
    const std::vector<ambe_t> voice = randomVoice();

    for (Rate rate : { Rate::BPS_4800, Rate::BPS_9600 }) {
        // Noise over the whole 12 kHz, about 2% of the voice bits wrong
        const float noise = (rate == Rate::BPS_4800) ? 550.0f : 850.0f;
        const result got = receive(transmission(testCall(rate), voice), rate,
                                   { .noise = noise });
        REQUIRE(got.call.source == 1234);
        REQUIRE(got.call.destination == 100);
        REQUIRE(got.ends == 1);
        REQUIRE(got.voice.size() == voice.size());

        size_t errors = 0;
        for (size_t i = 0; i < voice.size(); i++) {
            for (size_t j = 0; j < AMBE_BYTES; j++)
                errors += __builtin_popcount(voice[i][j] ^ got.voice[i][j]);
        }
        INFO("bit errors " << errors);
        REQUIRE(errors > 0);
        REQUIRE(errors < (voice.size() * 72 / 20));
    }
}

TEST_CASE("NXDN hears no call in noise", "[nxdn]")
{
    const std::vector<float> silence(48000 * 120, 0.0f);

    for (Rate rate : { Rate::BPS_4800, Rate::BPS_9600 }) {
        const result got = receive(silence, rate, { .noise = 3000.0f });
        REQUIRE(got.calls == 0);
        REQUIRE(got.ends == 0);
    }
}

TEST_CASE("NXDN RAN keeps other systems out", "[nxdn]")
{
    const std::vector<ambe_t> voice(8, TONE);
    const auto hz = transmission(testCall(Rate::BPS_4800), voice);

    REQUIRE(receive(hz, Rate::BPS_4800, {}, 5).voice == voice);
    REQUIRE(receive(hz, Rate::BPS_4800, {}, 6).calls == 0);
}

TEST_CASE("NXDN late entry into a call", "[nxdn]")
{
    const std::vector<ambe_t> voice = randomVoice();
    const auto hz = transmission(testCall(Rate::BPS_4800), voice);

    // In the middle of the second frame of the first superframe
    const std::vector<float> rest(hz.begin() + 4000 + 960 + 9600, hz.end());
    const result got = receive(rest, Rate::BPS_4800, {});
    REQUIRE(got.call.source == 1234);
    REQUIRE(got.voice.size() >= 16);
    REQUIRE(got.voice.back() == voice.back());
    REQUIRE(got.ends == 1);
}

TEST_CASE("NXDN never gives out the voice of an encrypted call", "[nxdn]")
{
    // A VCALL with each cipher, then a voice frame
    for (uint8_t cipher = 0; cipher < 4; cipher++) {
        FrameDecoder decoder;
        FrameEncoder encoder;
        frame_t frame;
        encoder.start(testCall(Rate::BPS_4800));
        encoder.encodeHeader(frame);

        facch_t message = {};
        message[0] = static_cast<uint8_t>(MessageType::VCALL);
        message[1] = 0x80;
        message[2] = static_cast<uint8_t>(CallType::INDIVIDUAL) << 5;
        message[4] = 7;
        message[6] = 9;
        message[7] = cipher << 6;
        Coding::scramble(frame);
        Coding::encodeFacch(message, &frame[48]);
        Coding::encodeFacch(message, &frame[120]);
        Coding::scramble(frame);

        auto soften = [](frame_t symbols) {
            for (auto &symbol : symbols)
                symbol *= SOFT_UNIT;
            return symbols;
        };
        softFrame_t soft = soften(frame);
        REQUIRE(decoder.decode(soft, 0) == FrameDecoder::Event::CALL);
        REQUIRE(decoder.call().cipher == static_cast<Cipher>(cipher));
        REQUIRE(decoder.call().type == CallType::INDIVIDUAL);
        REQUIRE(decoder.call().emergency);
        REQUIRE(decoder.call().source == 7);
        REQUIRE(decoder.call().destination == 9);

        std::array<ambe_t, 4> voice;
        voice.fill(TONE);
        encoder.encodeNext(frame, voice);
        soft = soften(frame);
        REQUIRE(decoder.decode(soft, 0) == FrameDecoder::Event::CALL);
        REQUIRE(decoder.voices() == ((cipher == 0) ? 4 : 0));
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

#include "M17Signal.hpp"
#include "protocols/DSTAR/FrameEncoder.hpp"
#include "protocols/DSTAR/Shaper.hpp"
#include "protocols/ModeDetector.hpp"
#include "protocols/NXDN/FrameEncoder.hpp"
#include "protocols/NXDN/Shaper.hpp"
#include "protocols/YSF/Constants.hpp"

using Signal = ModeDetector::Signal;
using hz_t = std::vector<float>;

static constexpr float RATE = 24000.0f;
static constexpr float UNITS_PER_HZ = 2.0f; // Of the discriminator
static constexpr size_t SPS = 5;

/*
 * What a signal goes through.
 */
struct channel {
    float noise = 0.0f;    ///< Standard deviation, Hz.
    float offset = 0.0f;   ///< Hz.
    float clock = 1.0f;    ///< Samples taken per sample sent.
    bool inverted = false; ///< Polarity.
    size_t skip = 0;       ///< Samples missed at the start.
};

/*
 * What the detector said.
 */
struct result {
    Signal first = Signal::NONE;
    float after = 0.0f; ///< Seconds to the first.
    size_t wrong = 0;   ///< Others than the one sent.
    size_t right = 0;
};

static result detect(const hz_t &hz, const Signal sent, const channel &path)
{
    std::mt19937 rng(42);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    ModeDetector detector;
    result out;
    size_t samples = 0;

    for (float at = path.skip + 0.3f; at < (hz.size() - 1); at += path.clock) {
        const size_t i = static_cast<size_t>(at);
        float value = hz[i] + ((at - i) * (hz[i + 1] - hz[i])) + path.offset;
        value += path.noise * gauss(rng);
        if (path.inverted)
            value = -value;

        const Signal got =
            detector.sample(static_cast<int16_t>(value * UNITS_PER_HZ));
        samples++;
        if (got == Signal::NONE)
            continue;
        if (out.first == Signal::NONE) {
            out.first = got;
            out.after = samples / RATE;
        }
        (got == sent) ? out.right++ : out.wrong++;
    }

    return out;
}

/*
 * Symbols through a filter, given as its gain over the frequency.
 */
template <typename F>
static hz_t shape(const std::vector<float> &symbols, const float level,
                  const F &gain)
{
    std::vector<float> taps(61);
    for (size_t i = 0; i < taps.size(); i++) {
        const float t = (static_cast<float>(i) - 30.0f) / RATE;
        float sum = 0.5f;
        for (float f = 5.0f; f < 2880.0f; f += 5.0f)
            sum += gain(f) * std::cos(2 * static_cast<float>(M_PI) * f * t);
        taps[i] = sum * 5.0f * 2.0f / 4800.0f;
    }

    hz_t hz((symbols.size() * SPS) + 400, 0.0f);
    for (size_t i = 0; i < symbols.size(); i++) {
        for (size_t k = 0; k < taps.size(); k++)
            hz[(i * SPS) + k] += symbols[i] * taps[k] * level;
    }
    return hz;
}

static float rootRaisedCosine(const float f)
{
    if (f < 1920.0f)
        return 1.0f;
    return std::cos(static_cast<float>(M_PI) * (f - 1920.0f) / 1920.0f);
}

static float raisedCosineOverSinc(const float f)
{
    const float root = rootRaisedCosine(f);
    const float x = static_cast<float>(M_PI) * f / 4800.0f;
    return root * root * x / std::sin(x);
}

static void appendWord(std::vector<float> &out, const uint64_t word,
                       const size_t symbols)
{
    static constexpr float LEVELS[] = { 1, 3, -1, -3 };
    for (size_t i = symbols; i-- > 0;)
        out.push_back(LEVELS[(word >> (2 * i)) & 3]);
}

static void appendRandom(std::vector<float> &out, const size_t symbols,
                         std::mt19937 &rng)
{
    for (size_t i = 0; i < symbols; i++)
        appendWord(out, rng() & 3, 1);
}

static hz_t dmrCall(const uint64_t sync, const bool bothSlots)
{
    std::mt19937 rng(1);
    std::vector<float> out;

    for (size_t burst = 0; burst < 60; burst++) {
        appendRandom(out, 54, rng);
        if ((burst % 6) == 0)
            appendWord(out, sync, 24);
        else
            appendRandom(out, 24, rng);
        appendRandom(out, 54, rng);
        out.insert(out.end(), 12, 0.0f);
        // The other slot: a call as well, or only a carrier
        if (bothSlots)
            appendRandom(out, 144, rng);
        else
            out.insert(out.end(), 144, 0.0f);
    }
    return shape(out, 648.0f, rootRaisedCosine);
}

static hz_t p25Call()
{
    std::mt19937 rng(2);
    std::vector<float> out;

    for (size_t unit = 0; unit < 20; unit++) {
        appendWord(out, 0x5575F5FF77FF, 24);
        appendRandom(out, 840, rng);
    }
    return shape(out, 600.0f, raisedCosineOverSinc);
}

static hz_t ysfCall()
{
    std::mt19937 rng(3);
    std::vector<float> out;

    for (size_t frame = 0; frame < 30; frame++) {
        for (const uint8_t byte : YSF::SYNC_WORD)
            appendWord(out, byte, 4);
        appendRandom(out, 460, rng);
    }
    return shape(out, 900.0f, rootRaisedCosine);
}

static hz_t m17Call()
{
    const auto symbols = M17Signal::m17Symbols(M17Signal::voiceFrames(60));
    return shape({ symbols.begin(), symbols.end() }, 800.0f, rootRaisedCosine);
}

/*
 * Every second sample of 48 kHz.
 */
static hz_t halve(const hz_t &hz)
{
    hz_t out;
    for (size_t i = 0; i < hz.size(); i += 2)
        out.push_back(hz[i]);
    return out;
}

static hz_t nxdnCall(const NXDN::Rate rate, const bool isSilent)
{
    static constexpr NXDN::ambe_t TONE = {
        0xCE, 0xA8, 0xFE, 0x83, 0xAC, 0xC4, 0x58, 0x20, 0x0A,
    };
    std::mt19937 rng(4);
    NXDN::FrameEncoder encoder;
    NXDN::Shaper shaper(rate);
    NXDN::frame_t frame;
    hz_t out;

    auto sendFrame = [&]() {
        for (const int8_t symbol : frame) {
            shaper.input(symbol);
            for (size_t i = 0; i < shaper.samplesPerSymbol(); i++)
                out.push_back(shaper.output());
        }
    };

    encoder.start({ 1234, 100, 5, rate, false });
    encoder.encodeHeader(frame);
    sendFrame();
    for (size_t i = 0; i < 40; i++) {
        std::array<NXDN::ambe_t, 4> voice;
        for (auto &ambe : voice) {
            ambe = TONE;
            for (auto &byte : ambe)
                byte = isSilent ? byte : (rng() & 0xFF);
        }
        encoder.encodeNext(frame, voice);
        sendFrame();
    }
    return halve(out);
}

static hz_t dstarCall(const bool isSilent)
{
    std::mt19937 rng(5);
    DSTAR::FrameEncoder encoder;
    DSTAR::Shaper shaper;
    hz_t out;

    auto send = [&](const bool bit) {
        shaper.input(bit ? 1 : -1);
        for (size_t i = 0; i < DSTAR::Shaper::SPS; i++)
            out.push_back(shaper.output());
    };

    encoder.start({ "DIRECT", "DIRECT", "CQCQCQ", "OM1ABC", "TEST", 0 }, "");
    for (size_t i = 0; i < DSTAR::FrameEncoder::START_BITS; i++)
        send(encoder.startBit(i));
    for (size_t i = 0; i < 150; i++) {
        std::array<uint8_t, DSTAR::FRAME_BITS / 8> bytes;
        DSTAR::voice_t voice = DSTAR::SILENCE;
        for (auto &byte : voice)
            byte = isSilent ? byte : (rng() & 0xFF);
        encoder.encodeNext(voice, bytes);
        for (size_t j = 0; j < DSTAR::FRAME_BITS; j++)
            send(((bytes[j / 8] >> (j % 8)) & 1) != 0);
    }
    return halve(out);
}

struct sent {
    const char *name;
    Signal signal;
    hz_t hz;
    float late; ///< Longest time to the detection, s.
};

static const std::vector<sent> &calls()
{
    static const std::vector<sent> list = {
        { "DMR repeater", Signal::DMR, dmrCall(0x755FD7DF75F7, true), 0.4f },
        { "DMR data", Signal::DMR, dmrCall(0xDFF57D75DF5D, true), 0.4f },
        { "DMR radio", Signal::DMR, dmrCall(0x7F7D5DD57DFD, false), 0.4f },
        { "DMR slot 1", Signal::DMR, dmrCall(0x5D577F7757FF, false), 0.4f },
        { "DMR slot 2", Signal::DMR, dmrCall(0x7DFFD5F55D5F, false), 0.4f },
        { "P25", Signal::P25, p25Call(), 0.4f },
        { "D-STAR", Signal::DSTAR, dstarCall(false), 0.5f },
        { "D-STAR silence", Signal::DSTAR, dstarCall(true), 0.5f },
        { "Fusion", Signal::YSF, ysfCall(), 0.3f },
        { "NXDN 4800", Signal::NXDN_4800,
          nxdnCall(NXDN::Rate::BPS_4800, false), 0.5f },
        { "NXDN 9600", Signal::NXDN_9600,
          nxdnCall(NXDN::Rate::BPS_9600, false), 0.3f },
        { "NXDN 4800 tone", Signal::NXDN_4800,
          nxdnCall(NXDN::Rate::BPS_4800, true), 0.5f },
        { "NXDN 9600 tone", Signal::NXDN_9600,
          nxdnCall(NXDN::Rate::BPS_9600, true), 0.3f },
        { "M17", Signal::M17, m17Call(), 0.4f },
    };
    return list;
}

static void checkAll(const channel &path, const float later = 0.0f)
{
    for (const sent &call : calls()) {
        const result got = detect(call.hz, call.signal, path);
        INFO(call.name << ": " << static_cast<int>(got.first) << " after "
                       << got.after << " s, " << got.right << " right, "
                       << got.wrong << " wrong");
        CHECK(got.first == call.signal);
        CHECK(got.after < (call.late + later));
        CHECK(got.wrong == 0);
    }
}

TEST_CASE("Each digital mode is found", "[detector]")
{
    checkAll({});
}

TEST_CASE("Digital modes joined late", "[detector]")
{
    channel path;
    for (size_t skip = 3000; skip < 20000; skip += 3700) {
        path.skip = skip;
        checkAll(path);
    }
}

TEST_CASE("Digital modes with a frequency and a clock error", "[detector]")
{
    channel path;
    path.offset = 700.0f;
    path.clock = 1.00002f;
    checkAll(path);
    path.offset = -700.0f;
    path.inverted = true;
    checkAll(path);
}

TEST_CASE("Digital modes in noise", "[detector]")
{
    channel path;
    path.noise = 600.0f;
    checkAll(path, 0.5f);
}

TEST_CASE("Nothing is found in noise and tones", "[detector]")
{
    static constexpr size_t SECONDS = 60;
    const hz_t none(SECONDS * static_cast<size_t>(RATE), 0.0f);
    channel path;
    path.noise = 3000.0f;
    REQUIRE(detect(none, Signal::NONE, path).first == Signal::NONE);

    for (const float tone : { 88.5f, 440.0f, 1000.0f, 1750.0f, 2400.0f }) {
        hz_t hz(5 * static_cast<size_t>(RATE));
        for (size_t i = 0; i < hz.size(); i++)
            hz[i] = 2500.0f
                  * std::sin(2 * static_cast<float>(M_PI) * tone * i / RATE);
        path.noise = 50.0f;
        REQUIRE(detect(hz, Signal::NONE, path).first == Signal::NONE);
    }
}

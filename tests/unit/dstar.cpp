/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/DSTAR/Demodulator.hpp"
#include "protocols/DSTAR/FrameEncoder.hpp"
#include "protocols/DSTAR/PositionReader.hpp"
#include "protocols/DSTAR/Shaper.hpp"
#include "protocols/DSTAR/SlowDataDecoder.hpp"

using namespace DSTAR;

static constexpr float UNITS_PER_HZ = 2.0f; // Of the discriminator
static constexpr size_t FRAMES = 100;

/*
 * What a signal goes through.
 */
struct channel {
    float noise = 0.0f;    ///< Standard deviation, Hz.
    float offset = 0.0f;   ///< Hz.
    float clock = 1.0f;    ///< Samples taken per sample sent.
    size_t skip = 0;       ///< Samples missed at the start.
    bool inverted = false; ///< Polarity.
};

/*
 * What came out.
 */
struct result {
    std::vector<voice_t> voice; ///< Once locked.
    std::string text;
    Header header = {};
    size_t headers = 0;
    size_t badHeaders = 0;
    size_t ends = 0;
    size_t losses = 0;
};

static const Header CALL = {
    "DIRECT", "DIRECT", "CQCQCQ", "OM1ABC", "TEST", 0,
};

/*
 * Start and first three frames, first bit first, that scripts/dv_test.py makes
 * of the document without this code: CALL, with the message HELLO and silence.
 */
static const std::string REFERENCE_START =
    "AAAAAAAAAAAAAAAAECA03967C6E4047A222A0A7CAA71BA85"
    "1AF5C1ADB0DB18C136D8D3AA98899067E25FF5825634A811"
    "B23783F9DE0BA546AE3F96D3CD5C70E266CF73E842E8177B"
    "95AAEAF9A9C14D95270296AC407EA5DDF1EB24CAC";
static const std::string REFERENCE_FRAMES =
    "79B14C116458FC8617AAB46879B14C116458FC86170CE06B"
    "79B14C116458FC86173CC03B";

static std::vector<voice_t> randomVoice()
{
    std::mt19937 rng(7);
    std::vector<voice_t> voice(FRAMES);
    for (auto &frame : voice) {
        for (auto &byte : frame)
            byte = rng() & 0xFF;
    }
    return voice;
}

/*
 * Bits of a transmission.
 */
static std::vector<bool> transmission(const std::vector<voice_t> &voice,
                                      const char *text)
{
    FrameEncoder encoder;
    std::vector<bool> bits;

    encoder.start(CALL, text);
    for (size_t i = 0; i < FrameEncoder::START_BITS; i++)
        bits.push_back(encoder.startBit(i));
    for (const voice_t &frame : voice) {
        std::array<uint8_t, FRAME_BITS / 8> bytes;
        encoder.encodeNext(frame, bytes);
        for (size_t i = 0; i < FRAME_BITS; i++)
            bits.push_back(((bytes[i / 8] >> (i % 8)) & 1) != 0);
    }
    for (size_t i = 0; i < (8 * VOICE_BYTES); i++)
        bits.push_back(((SILENCE[i / 8] >> (i % 8)) & 1) != 0);
    for (size_t i = 0; i < LAST_BITS; i++)
        bits.push_back(FrameEncoder::endBit(i));

    return bits;
}

/*
 * Frequency at 48 kHz, with some carrier around it.
 */
static std::vector<float> modulate(const std::vector<bool> &bits)
{
    Shaper shaper;
    std::vector<float> hz(4000, 0.0f);

    auto send = [&](const int8_t level) {
        shaper.input(level);
        for (size_t i = 0; i < Shaper::SPS; i++)
            hz.push_back(shaper.output());
    };
    for (const bool bit : bits)
        send(bit ? 1 : -1);
    for (size_t i = 0; i < 400; i++)
        send(0);

    return hz;
}

static result receive(const std::vector<float> &hz, const channel &path)
{
    std::mt19937 rng(42);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    Demodulator demod;
    SlowDataDecoder slow;
    result out;

    for (float at = path.skip + 0.3f; at < (hz.size() - 1);
         at += 2.0f * path.clock) {
        const size_t i = static_cast<size_t>(at);
        float value = hz[i] + ((at - i) * (hz[i + 1] - hz[i])) + path.offset;
        value += path.noise * gauss(rng);
        if (path.inverted)
            value = -value;

        switch (demod.sample(static_cast<int16_t>(value * UNITS_PER_HZ))) {
            case Demodulator::Event::HEADER: {
                header_t bytes;
                const bool good = Coding::decodeHeader(demod.header(), bytes);
                demod.setConfirmed(good);
                if (good) {
                    out.headers++;
                    out.header.parse(bytes);
                } else {
                    out.badHeaders++;
                }
                break;
            }
            case Demodulator::Event::FRAME:
                if (demod.isLocked() == false)
                    break;
                out.voice.push_back(demod.voice());
                if (demod.hasData()
                    && (slow.take(demod.data(), demod.place())
                        == SlowDataDecoder::Event::TEXT))
                    out.text = slow.text();
                break;
            case Demodulator::Event::END:
                out.ends++;
                break;
            case Demodulator::Event::LOST:
                out.losses++;
                break;
            default:
                break;
        }
    }

    return out;
}

static void checkClean(const channel &path)
{
    const std::vector<voice_t> voice = randomVoice();
    result got = receive(modulate(transmission(voice, "Hello from OpenRTX")),
                         path);

    REQUIRE(got.headers == 1);
    REQUIRE(std::string(got.header.my) == "OM1ABC");
    REQUIRE(std::string(got.header.suffix) == "TEST");
    REQUIRE(std::string(got.header.ur) == "CQCQCQ");
    REQUIRE(std::string(got.header.rpt1) == "DIRECT");
    REQUIRE(std::string(got.header.rpt2) == "DIRECT");
    REQUIRE(got.text == "Hello from OpenRTX  ");
    REQUIRE(got.ends == 1);
    REQUIRE(got.losses == 0);
    // The end follows a voice frame, which counts as well
    REQUIRE(got.voice.size() >= voice.size());
    got.voice.resize(voice.size());
    REQUIRE(got.voice == voice);
}

static size_t wrongBits(const std::vector<voice_t> &a,
                        const std::vector<voice_t> &b)
{
    size_t wrong = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); i++) {
        for (size_t j = 0; j < VOICE_BYTES; j++)
            wrong += __builtin_popcount(a[i][j] ^ b[i][j]);
    }
    return wrong;
}

static std::string hex(const std::vector<bool> &bits, const size_t from,
                       const size_t count)
{
    static const char DIGITS[] = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < count; i += 4) {
        size_t value = 0;
        for (size_t j = i; j < (i + 4); j++)
            value = (value << 1) | ((j < count) && bits[from + j] ? 1 : 0);
        out += DIGITS[value];
    }
    return out;
}

TEST_CASE("D-STAR bits against an independent encoder", "[dstar]")
{
    const std::vector<bool> bits =
        transmission(std::vector<voice_t>(3, SILENCE), "HELLO");

    REQUIRE(hex(bits, 0, FrameEncoder::START_BITS) == REFERENCE_START);
    REQUIRE(hex(bits, FrameEncoder::START_BITS, 3 * FRAME_BITS)
            == REFERENCE_FRAMES);
}

TEST_CASE("D-STAR scrambler sequence", "[dstar]")
{
    // Ap1.1 of STD7.0: 00001110 11110010 11001001, first bit in bit 0 here
    data_t data = {};
    Coding::scramble(data);
    REQUIRE(data == data_t{ 0x70, 0x4F, 0x93 });
}

TEST_CASE("D-STAR header with wrong bits", "[dstar]")
{
    header_t bytes;
    headerBits_t sent;
    CALL.build(bytes);
    Coding::encodeHeader(bytes, sent);

    softHeader_t soft;
    for (size_t i = 0; i < HEADER_BITS; i++) {
        const bool bit = ((sent[i / 8] >> (i % 8)) & 1) != 0;
        soft[i] = bit ? SOFT_UNIT : -SOFT_UNIT;
    }
    // A fade of 10 bits, and one of 25 bits wrong all over
    for (size_t i = 300; i < 310; i++)
        soft[i] = 0;
    for (size_t i = 0; i < HEADER_BITS; i += 25)
        soft[i] = -soft[i];

    header_t got;
    REQUIRE(Coding::decodeHeader(soft, got));
    REQUIRE(got == bytes);

    soft.fill(0);
    REQUIRE(Coding::decodeHeader(soft, got) == false);
}

TEST_CASE("D-STAR through the modem", "[dstar]")
{
    checkClean({});
}

TEST_CASE("D-STAR with a frequency error", "[dstar]")
{
    channel path;
    path.offset = 1000.0f;
    checkClean(path);
    path.offset = -1000.0f;
    checkClean(path);
}

TEST_CASE("D-STAR with a clock error", "[dstar]")
{
    channel path;
    path.clock = 1.00002f;
    checkClean(path);
    path.clock = 0.99998f;
    checkClean(path);
}

TEST_CASE("D-STAR with inverted polarity", "[dstar]")
{
    channel path;
    path.inverted = true;
    checkClean(path);
}

TEST_CASE("D-STAR in noise", "[dstar]")
{
    const std::vector<voice_t> voice = randomVoice();
    channel path;
    path.noise = 1000.0f;
    const result got = receive(modulate(transmission(voice, "Hello")), path);
    const float ratio = static_cast<float>(wrongBits(got.voice, voice))
                      / (FRAMES * 8 * VOICE_BYTES);

    CAPTURE(ratio);
    REQUIRE(got.headers == 1);
    REQUIRE(std::string(got.header.my) == "OM1ABC");
    REQUIRE(got.voice.size() >= voice.size());
    REQUIRE(ratio < 0.05f);
    REQUIRE(got.ends == 1);
}

TEST_CASE("D-STAR joined late", "[dstar]")
{
    const std::vector<voice_t> voice = randomVoice();
    channel path;
    // After the header: the sync of frame 21, then that of 42 for certainty
    path.skip = 20000;
    const result got = receive(modulate(transmission(voice, "Late")), path);

    REQUIRE(got.headers == 0);
    REQUIRE(got.text == "Late                ");
    REQUIRE(got.ends == 1);
    REQUIRE(got.voice.size() >= 50);
    REQUIRE(got.voice[0] == voice[42]);
}

TEST_CASE("D-STAR signal that disappears", "[dstar]")
{
    std::vector<float> hz = modulate(transmission(randomVoice(), ""));
    std::fill(hz.begin() + 40000, hz.end(), 0.0f);
    hz.resize(200000);
    channel path;
    path.noise = 300.0f;
    const result got = receive(hz, path);

    REQUIRE(got.headers == 1);
    REQUIRE(got.ends == 0);
    REQUIRE(got.losses == 1);
}

TEST_CASE("No D-STAR call in noise", "[dstar]")
{
    channel path;
    path.noise = 2000.0f;
    const result got = receive(std::vector<float>(48000 * 120, 0.0f), path);

    CAPTURE(got.badHeaders, got.losses);
    REQUIRE(got.headers == 0);
    REQUIRE(got.voice.empty());
}

/*
 * Lines and positions through blocks of slow data.
 */
static SlowDataDecoder::Event sendLine(SlowDataDecoder &decoder,
                                       const std::string &line)
{
    SlowDataDecoder::Event last = SlowDataDecoder::Event::NONE;
    size_t place = 1;

    for (size_t i = 0; i < line.size(); i += 5) {
        uint8_t block[6] = { 0x30, 0x66, 0x66, 0x66, 0x66, 0x66 };
        const size_t length = std::min<size_t>(5, line.size() - i);
        block[0] |= length;
        memcpy(&block[1], &line[i], length);
        for (size_t half = 0; half < 2; half++) {
            data_t data;
            memcpy(data.data(), &block[3 * half], 3);
            Coding::scramble(data);
            const auto event = decoder.take(data, place);
            place = (place % 20) + 1;
            if (event != SlowDataDecoder::Event::NONE)
                last = event;
        }
    }

    return last;
}

TEST_CASE("Positions in D-STAR slow data", "[dstar]")
{
    SlowDataDecoder decoder;
    PositionReader reader;
    struct aprs_station station;

    SECTION("NMEA")
    {
        REQUIRE(sendLine(decoder, "$GPGGA,092750.000,5321.6802,N,00630.3372,W,"
                                  "1,8,1.03,61.7,M,55.2,M,,*76\r\n")
                == SlowDataDecoder::Event::LINE);
        REQUIRE(reader.read(decoder.line(), "OM1ABC", station));
        REQUIRE(std::string(station.callsign) == "OM1ABC");
        REQUIRE(std::abs(station.latitude - 53361337) < 20);
        REQUIRE(std::abs(station.longitude + 6505620) < 20);
    }

    SECTION("NMEA with a wrong letter")
    {
        sendLine(decoder, "$GPGGA,092750.000,5321.6812,N,00630.3372,W,"
                          "1,8,1.03,61.7,M,55.2,M,,*76\r\n");
        REQUIRE(reader.read(decoder.line(), "OM1ABC", station) == false);
    }

    SECTION("D-PRS")
    {
        std::string report =
            "OM1ABC-7>API51,DSTAR*:!4808.70N/01706.90E>On the road\r";
        const uint16_t sum = Coding::check(
            reinterpret_cast<const uint8_t *>(report.data()), report.size());
        char start[16];
        snprintf(start, sizeof(start), "$$CRC%04X,", sum);
        REQUIRE(sendLine(decoder, start + report)
                == SlowDataDecoder::Event::LINE);
        REQUIRE(reader.read(decoder.line(), "OM1ABC", station));
        REQUIRE(std::string(station.callsign) == "OM1ABC-7");
        REQUIRE(std::string(station.comment) == "On the road");
        REQUIRE(std::abs(station.latitude - 48145000) < 20);
        REQUIRE(std::abs(station.longitude - 17115000) < 20);
    }

    SECTION("D-PRS with another check counts when it comes twice")
    {
        const std::string line =
            "$$CRC0000,OM1ABC>API51,DSTAR*:!4808.70N/01706.90E>\r";
        sendLine(decoder, line);
        REQUIRE(reader.read(decoder.line(), "", station) == false);
        sendLine(decoder, line);
        REQUIRE(reader.read(decoder.line(), "", station));
    }
}

TEST_CASE("Header repeated in D-STAR slow data", "[dstar]")
{
    SlowDataDecoder decoder;
    header_t bytes;
    CALL.build(bytes);

    size_t place = 1;
    auto last = SlowDataDecoder::Event::NONE;
    for (size_t i = 0; i < HEADER_BYTES; i += 5) {
        const size_t length = std::min<size_t>(5, HEADER_BYTES - i);
        uint8_t block[6] = { 0x50, 0x66, 0x66, 0x66, 0x66, 0x66 };
        block[0] |= length;
        memcpy(&block[1], &bytes[i], length);
        for (size_t half = 0; half < 2; half++) {
            data_t data;
            memcpy(data.data(), &block[3 * half], 3);
            Coding::scramble(data);
            last = decoder.take(data, place++);
        }
    }

    REQUIRE(last == SlowDataDecoder::Event::HEADER);
    REQUIRE(decoder.header() == bytes);
}

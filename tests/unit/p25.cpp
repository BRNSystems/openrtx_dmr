/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

#include "protocols/P25/CallDecoder.hpp"
#include "protocols/P25/Demodulator.hpp"
#include "protocols/P25/Nid.hpp"

using namespace P25;

static constexpr uint16_t NAC = 0x293;
static constexpr float LEVEL_HZ = 600.0f;
static constexpr float UNITS_PER_HZ = 2.0f; // Of the discriminator
static constexpr size_t SPS = 10;           // At 48 kHz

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
    Call call = {};
    size_t calls = 0;
    size_t ends = 0;
    size_t lost = 0;
};

using bits_t = std::vector<bool>;

static void append(bits_t &bits, const uint64_t value, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        bits.push_back(((value >> (count - 1 - i)) & 1) != 0);
}

/*
 * A data unit as symbols, with the status symbols.
 */
static void appendUnit(std::vector<int8_t> &out, const UnitId id,
                       const bits_t &body)
{
    bits_t bits;
    append(bits, 0x5575F5FF77FF, 48);
    append(bits, Nid::encode((NAC << 4) | static_cast<uint8_t>(id)), 64);
    bits.insert(bits.end(), body.begin(), body.end());
    while ((bits.size() % 70) != 0)
        bits.push_back(false);

    for (size_t i = 0; i < bits.size(); i += 2) {
        const int8_t size = bits[i + 1] ? 3 : 1;
        out.push_back(bits[i] ? -size : size);
        if ((i % 70) == 68)
            out.push_back(1);
    }
}

/*
 * A voice unit: noise in place of the voice, and the six bits of each group.
 */
static void appendVoice(std::vector<int8_t> &out, const UnitId id,
                        const std::vector<uint8_t> &word, std::mt19937 &rng)
{
    bits_t body(1680 - 112);
    for (size_t i = 0; i < body.size(); i++)
        body[i] = (rng() & 1) != 0;
    for (size_t i = 0; i < (8 * word.size()); i++) {
        const size_t group = i / 6;
        body[400 - 112 + (184 * (group / 4)) + (10 * (group % 4)) + (i % 6)] =
            ((word[i / 8] >> (7 - (i % 8))) & 1) != 0;
    }
    appendUnit(out, id, body);
}

/*
 * A call of some superframes, between the header and the terminator.
 */
static std::vector<int8_t> makeCall(const std::vector<uint8_t> &control,
                                    const uint8_t algorithm,
                                    const size_t superframes)
{
    std::mt19937 rng(3);
    std::vector<int8_t> out;
    std::vector<uint8_t> encryption(12);

    encryption[9] = algorithm;
    encryption[10] = 0x12;
    encryption[11] = 0x34;
    for (size_t i = 0; i < 40; i++)
        out.push_back(((i % 4) < 2) ? 3 : -3);
    appendUnit(out, UnitId::HEADER, bits_t(658));
    for (size_t i = 0; i < superframes; i++) {
        appendVoice(out, UnitId::VOICE_1, control, rng);
        // The message indicator is another one each time
        for (size_t k = 0; k < 9; k++)
            encryption[k] = rng() & 0xFF;
        appendVoice(out, UnitId::VOICE_2, encryption, rng);
    }
    appendUnit(out, UnitId::TERMINATOR, bits_t(28));
    return out;
}

/*
 * Transmit filter of the specification: raised cosine from 1920 to 2880 Hz
 * over the average of a symbol.
 */
static std::vector<float> transmitFilter()
{
    std::vector<float> taps(121);
    for (size_t i = 0; i < taps.size(); i++) {
        const float t = (static_cast<float>(i) - 60.0f) / 48000.0f;
        float sum = 0.5f;
        for (float f = 5.0f; f < 2880.0f; f += 5.0f) {
            const float x = static_cast<float>(M_PI) * f;
            const float rc = (f < 1920.0f) ?
                                 1.0f :
                                 (0.5f + (0.5f * std::cos(2 * x / 1920.0f)));
            const float average = std::sin(x / 4800.0f) / (x / 4800.0f);
            sum += rc / average * std::cos(2 * x * t);
        }
        taps[i] = sum * 5.0f * 2.0f / 4800.0f;
    }
    return taps;
}

static result receive(const std::vector<int8_t> &symbols,
                      const channel &through)
{
    static const std::vector<float> taps = transmitFilter();
    std::vector<float> hz((symbols.size() * SPS) + 4000);
    for (size_t i = 0; i < symbols.size(); i++) {
        for (size_t k = 0; k < taps.size(); k++)
            hz[1000 + (i * SPS) + k] += symbols[i] * taps[k] * LEVEL_HZ;
    }

    std::mt19937 rng(5);
    std::normal_distribution<float> noise(0.0f, 1.0f);
    Demodulator demodulator;
    CallDecoder decoder;
    result r;

    for (float at = 0.0f; at < (hz.size() - 1); at += 2.0f * through.clock) {
        const size_t whole = static_cast<size_t>(at);
        const float part = at - whole;
        float value = (hz[whole] * (1.0f - part)) + (hz[whole + 1] * part);
        value += through.offset + (through.noise * noise(rng));
        value *= through.inverted ? -UNITS_PER_HZ : UNITS_PER_HZ;

        const Demodulator::Event event =
            demodulator.sample(static_cast<int16_t>(value));
        if (event == Demodulator::Event::LOST)
            r.lost++;
        if (event != Demodulator::Event::UNIT)
            continue;

        const Nid &nid = demodulator.nid();
        switch (
            decoder.take(nid.unit(), nid.accessCode(), demodulator.unit())) {
            case CallDecoder::Event::CALL:
                r.calls++;
                r.call = decoder.call();
                break;
            case CallDecoder::Event::END:
                r.ends++;
                break;
            default:
                break;
        }
    }

    return r;
}

static const std::vector<uint8_t> GROUP_CALL = {
    0x00, 0x00, 0x80, 0x00, 0x00, 0x64, 0x12, 0xD6, 0x87,
};

static void requireGroupCall(const result &r)
{
    REQUIRE(r.call.accessCode == NAC);
    REQUIRE(r.call.source == 0x12D687);
    REQUIRE(r.call.destination == 100);
    REQUIRE(r.call.emergency);
    REQUIRE(r.call.individual == false);
    REQUIRE(r.call.algorithm == CallDecoder::CLEAR);
    REQUIRE(r.call.key == 0x1234);
}

TEST_CASE("P25 network identifier as in the published example", "[p25]")
{
    REQUIRE(Nid::encode(0x054C) == 0x054C896C7435CF7CULL);

    // Rows 1 and 16 of the generator matrix, parity in octal
    REQUIRE(Nid::encode(0x8000) == (0x8000000000000000 | 06331141367235452));
    REQUIRE(Nid::encode(0x0001) == (0x0001000000000000 | 04662302756473127));
}

TEST_CASE("P25 network identifier with errors", "[p25]")
{
    std::mt19937 rng(1);

    for (size_t errors = 0; errors <= 8; errors++) {
        for (size_t run = 0; run < 20; run++) {
            const uint16_t code = rng() & 0xFFF;
            uint64_t word = Nid::encode((code << 4) | 0xA);
            uint64_t wrong = 0;
            while (__builtin_popcountll(wrong) < static_cast<int>(errors))
                wrong |= 1ULL << (rng() & 63);

            Nid nid;
            REQUIRE(nid.decode(word ^ wrong));
            REQUIRE(nid.accessCode() == code);
            REQUIRE(nid.unit() == UnitId::VOICE_2);
        }
    }
}

TEST_CASE("P25 random words are no network identifier", "[p25]")
{
    std::mt19937_64 rng(2);
    size_t found = 0;

    for (size_t i = 0; i < 300; i++) {
        Nid nid;
        if (nid.decode(rng()))
            found++;
    }
    REQUIRE(found <= 1);
}

TEST_CASE("P25 group call", "[p25]")
{
    const std::vector<int8_t> call = makeCall(GROUP_CALL, 0x80, 4);
    const result r = receive(call, {});

    requireGroupCall(r);
    REQUIRE(r.calls == 9);
    REQUIRE(r.ends == 1);
    REQUIRE(r.lost == 0);
}

TEST_CASE("P25 call through a bad channel", "[p25]")
{
    const std::vector<int8_t> call = makeCall(GROUP_CALL, 0x80, 8);

    SECTION("Inverted")
    {
        channel c;
        c.inverted = true;
        requireGroupCall(receive(call, c));
    }
    SECTION("Off by 1 kHz")
    {
        channel c;
        c.offset = 1000.0f;
        requireGroupCall(receive(call, c));
        c.offset = -1000.0f;
        requireGroupCall(receive(call, c));
    }
    SECTION("Clock 20 ppm off")
    {
        channel c;
        c.clock = 1.00002f;
        requireGroupCall(receive(call, c));
        c.clock = 0.99998f;
        requireGroupCall(receive(call, c));
    }
    SECTION("Noise")
    {
        channel c;
        c.noise = 700.0f;
        requireGroupCall(receive(call, c));
    }
}

TEST_CASE("P25 encrypted call to one radio", "[p25]")
{
    const std::vector<uint8_t> control = {
        0x03, 0x00, 0x00, 0x01, 0x02, 0x03, 0x00, 0x30, 0x39,
    };
    const result r = receive(makeCall(control, 0x81, 3), {});

    REQUIRE(r.call.individual);
    REQUIRE(r.call.destination == 0x010203);
    REQUIRE(r.call.source == 12345);
    REQUIRE(r.call.algorithm == 0x81);
}

TEST_CASE("P25 proprietary call has no names", "[p25]")
{
    const std::vector<uint8_t> control = {
        0x00, 0x90, 0x00, 0x01, 0x02, 0x03, 0x00, 0x30, 0x39,
    };
    const result r = receive(makeCall(control, 0x80, 3), {});

    REQUIRE(r.calls > 0);
    REQUIRE(r.call.source == 0);
}

TEST_CASE("P25 lost call", "[p25]")
{
    std::vector<int8_t> call = makeCall(GROUP_CALL, 0x80, 2);
    call.resize(call.size() - 300);
    call.resize(call.size() + 4000, 0);
    const result r = receive(call, {});

    REQUIRE(r.ends == 0);
    REQUIRE(r.lost == 1);
}

TEST_CASE("P25 no call in noise", "[p25]")
{
    channel c;
    c.noise = 3000.0f;
    const result r = receive(std::vector<int8_t>(60 * 4800, 0), c);

    REQUIRE(r.calls == 0);
    REQUIRE(r.ends == 0);
}

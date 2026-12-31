/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <complex>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/Beacon406Receiver.hpp"
#include "protocols/data/beacon406.h"
#include "signal_file.hpp"

/// C/S T.001, B1: a short message, bits 25 to 112.
static const std::string SHORT = "0101011011100110100000000100"
                                 "0000000000100010000000100000"
                                 "0000100101100101010100100101"
                                 "0000";

/*
 * Remainder of a message by a generator polynomial, as in annex B.
 */
static std::string parity(const std::string &data, const std::string &poly)
{
    std::string rest = data + std::string(poly.size() - 1, '0');
    for (size_t i = 0; i < data.size(); i++) {
        for (size_t j = 0; (rest[i] == '1') && (j < poly.size()); j++) {
            if (j > 0)
                rest[i + j] = (rest[i + j] == poly[j]) ? '0' : '1';
        }
    }
    return rest.substr(data.size());
}

static std::string binary(const uint32_t value, const int count)
{
    std::string bits;
    for (int i = count - 1; i >= 0; i--)
        bits += ((value >> i) & 1) ? '1' : '0';
    return bits;
}

/*
 * A message from bits 25 to 85, and 107 to 132 for a long one.
 */
static std::string message(const std::string &first,
                           const std::string &second = "000000")
{
    REQUIRE(first.size() == 61);
    std::string all = first + parity(first, "1001101101100111100011") + second;
    if (second.size() == 26)
        all += parity(second, "1010100111001");
    return all;
}

static int decode(std::string bits, struct beacon406 &beacon,
                  const bool selfTest = false)
{
    uint8_t bytes[BEACON406_BYTES] = {};
    for (size_t i = 0; i < bits.size(); i++)
        bytes[i / 8] |= (bits[i] == '1') ? (0x80 >> (i % 8)) : 0;
    return beacon406_decode(bytes, selfTest, &beacon);
}

static std::string describe(const struct beacon406 &beacon)
{
    char text[68];
    beacon406_describe(&beacon, text, sizeof(text));
    return text;
}

static std::string describe(const std::string &bits)
{
    struct beacon406 beacon;
    REQUIRE(decode(bits, beacon) == 0);
    return describe(beacon);
}

struct Channel {
    double noise = 0.0;    ///< Of I and of Q, the carrier has 1.
    double offset = 0.0;   ///< Of the carrier, Hz.
    double baud = 400.0;   ///< Of the sender.
    double highPass = 0.0; ///< Of the audio path, Hz.
    double level = 2.0;    ///< Baseband for 1 Hz, negative inverts.
    double silence = 0.0;  ///< Seconds of noise before it.
};

/*
 * Baseband of an FM receiver for a phase modulated burst: IF filter,
 * discriminator and the filters of the audio path, 24 kHz.
 */
static std::vector<int16_t> receiveFm(const std::string &bits,
                                      const Channel &channel,
                                      const bool selfTest = false)
{
    static constexpr double RATE = 96000.0;
    static constexpr double EDGE = 190e-6; // 150 us from 10 to 90 %
    std::mt19937 rng(406);
    std::normal_distribution<double> normal(0.0, 1.0);
    const std::string all = std::string(15, '1')
                          + (selfTest ? "011010000" : "000101111") + bits;
    const auto level = [&all](const double bit) {
        if ((bit < 0.0) || (bit >= all.size()))
            return 0.0;
        const double sign = (all[static_cast<size_t>(bit)] == '1') ? 1.1 : -1.1;
        return (fmod(bit, 1.0) < 0.5) ? sign : -sign;
    };

    std::vector<int16_t> out;
    const double start = channel.silence + 0.16;
    const double seconds = start + (all.size() / channel.baud) + 0.1;
    std::complex<double> poles[4];
    std::complex<double> before(1.0, 0.0);
    double phase = 0.0;
    double low[2] = {};
    double mean = channel.offset;
    for (size_t n = 0; n < (seconds * RATE); n++) {
        const double t = (n / RATE) - start;
        // A straight edge between the two levels
        double value = 0.0;
        for (int i = 0; i < 8; i++)
            value += level((t - (EDGE * i / 8.0)) * channel.baud) / 8.0;
        phase += 2.0 * M_PI * channel.offset / RATE;

        std::complex<double> in = std::polar(1.0, phase + value);
        if ((n / RATE) < channel.silence)
            in = 0.0;
        in += channel.noise * std::complex<double>(normal(rng), normal(rng));
        // Four poles of 14 kHz: some 25 kHz wide in all
        for (std::complex<double> &pole : poles) {
            pole += (in - pole) * (1.0 - exp(-2.0 * M_PI * 14000.0 / RATE));
            in = pole;
        }
        double f = std::arg(in * std::conj(before)) * RATE / (2.0 * M_PI);
        before = in;
        for (double &pole : low) {
            pole += (f - pole) * (1.0 - exp(-2.0 * M_PI * 5000.0 / RATE));
            f = pole;
        }
        if (channel.highPass > 0.0)
            mean += (f - mean) * 2.0 * M_PI * channel.highPass / RATE;
        else
            mean = 0.0;
        if ((n % 4) == 0)
            out.push_back(static_cast<int16_t>(
                fmax(-32768.0, fmin(32767.0, (f - mean) * channel.level))));
    }
    return out;
}

static std::vector<struct beacon406>
receive(const std::vector<int16_t> &samples)
{
    static constexpr size_t BLOCK = 480;
    auto receiver = std::make_unique<Beacon406Receiver>();
    std::vector<struct beacon406> heard;

    REQUIRE(sizeof(Beacon406Receiver) < 2048);
    for (size_t pos = 0; (pos + BLOCK) <= samples.size(); pos += BLOCK) {
        if (receiver->update(&samples[pos], BLOCK))
            heard.push_back(receiver->message());
    }
    return heard;
}

/// The position of the example in B2, a test beacon of country 0.
static std::string located()
{
    // 43 32 N, 1 28 E: 43.5 and +2 min; 1.5 and -2 min
    return message("10" + binary(0, 10) + "1110" + binary(1234, 24) + "0"
                       + binary(174, 9) + "0" + binary(6, 10),
                   "1101"
                   "10"
                   "1"
                   "00010"
                   "0000"
                   "0"
                   "00010"
                   "0000");
}

TEST_CASE("Beacon examples of the standard", "[beacon406]")
{
    struct beacon406 beacon;

    REQUIRE(decode(SHORT, beacon) == 0);
    REQUIRE(std::string(beacon.id) == "ADCD00800440401");
    REQUIRE(beacon.country == 366);
    REQUIRE(beacon.kind == BEACON406_EPIRB);
    REQUIRE_FALSE(beacon.test);
    REQUIRE_FALSE(beacon.hasPosition);
    REQUIRE(describe(beacon) == "Distress EPIRB ADCD00800440401, country 366");

    // The same as a self-test
    REQUIRE(decode(SHORT, beacon, true) == 0);
    REQUIRE(describe(beacon) == "TEST EPIRB ADCD00800440401, country 366");

    // B2: the second part, with its position. The first 26 bits there are
    // those of a user-location protocol
    const std::string second = "10010101110000000000010111";
    REQUIRE(parity(second, "1010100111001") == "000101010001");
    const std::string first = SHORT.substr(0, 61);
    REQUIRE(decode(message("1" + first.substr(1), second), beacon) == 0);
    REQUIRE(beacon.hasPosition);
    REQUIRE(labs(beacon.latitude - 43533333) <= 1);
    REQUIRE(labs(beacon.longitude - 1466666) <= 1);
}

TEST_CASE("Beacon identities", "[beacon406]")
{
    struct beacon406 beacon;
    const std::string country = binary(0, 10);

    // Table A3: "123456" of a ship, a call sign with two spaces
    REQUIRE(decode(message("01" + country + "010"
                           + "011101"
                             "011001"
                             "010000"
                             "001010"
                             "000001"
                             "010101"
                             "001101"
                             "0000"),
                   beacon)
            == 0);
    REQUIRE(std::string(beacon.owner) == "000123456");
    REQUIRE(beacon.kind == BEACON406_EPIRB);

    REQUIRE(decode(message("01" + country + "110"
                           + "110100"
                             "100001"
                             "100001"
                             "110000"
                             "0001"
                             "0010"
                             "1010"
                             "001101"
                             "0000"),
                   beacon)
            == 0);
    REQUIRE(std::string(beacon.owner) == "STTE12");

    // Location protocols: the MMSI in binary, a 24-bit address, a person
    const auto location = [&country](const std::string &code,
                                     const uint32_t number) {
        return message("10" + country + code + binary(number, 24) + "0"
                           + binary(0x1FF, 9) + "0" + binary(0x3FF, 10),
                       "1101"
                       "10"
                       "1"
                       "00000"
                       "1111"
                       "1"
                       "00000"
                       "1111");
    };
    REQUIRE(decode(location("0010", 123456 << 4), beacon) == 0);
    REQUIRE(std::string(beacon.owner) == "000123456");
    REQUIRE_FALSE(beacon.hasPosition);
    REQUIRE(decode(location("0011", 0xABCDEF), beacon) == 0);
    REQUIRE(std::string(beacon.owner) == "ABCDEF");
    REQUIRE(beacon.kind == BEACON406_ELT);
    REQUIRE(decode(location("0111", (5 << 14) + 99), beacon) == 0);
    REQUIRE(std::string(beacon.owner) == "S99");
    REQUIRE(describe(beacon).find("Distress PLB ") == 0);

    // Every protocol for tests says so
    REQUIRE(describe(message("01" + country + "111" + std::string(46, '0')))
                .find("TEST beacon ")
            == 0);
    REQUIRE(describe(location("1110", 1)).find("TEST beacon ") == 0);
    REQUIRE(describe(location("1111", 1)).find("TEST beacon ") == 0);
    REQUIRE(describe(location("1101", 3 << 22)).find("TEST beacon ") == 0);
    REQUIRE(describe(message("10" + country
                                 + "1001"
                                   "00"
                                 + std::string(24, '0')
                                 + "011111111"
                                   "0111111111",
                             "00001111"
                             "100001111"
                             "100001111"))
                .find("TEST ELT ")
            == 0);

    // The alert of an aircraft taken back (A3.3.8.5)
    REQUIRE(describe(message("10" + country
                                 + "1001"
                                   "00"
                                 + binary(0xABCDEF, 24)
                                 + "111111010"
                                   "1111111010",
                             "00111100"
                             "011110000"
                             "011110000"))
                .find("Cancelled ELT ")
            == 0);
}

TEST_CASE("Beacon positions", "[beacon406]")
{
    struct beacon406 beacon;
    REQUIRE(decode(located(), beacon) == 0);
    REQUIRE(beacon.hasPosition);
    REQUIRE(labs(beacon.latitude - 43533333) <= 1);
    REQUIRE(labs(beacon.longitude - 1466666) <= 1);
    REQUIRE(describe(beacon)
            == "TEST beacon " + std::string(beacon.id)
                   + ", country 0, 43 32.0N 1 28.0E");

    // The identity does not change with the position (A3.2)
    const std::string id = beacon.id;
    std::string nowhere = located().substr(0, 40) + "0" + binary(0x1FF, 9) + "0"
                        + binary(0x3FF, 10);
    REQUIRE(decode(message(nowhere, "1101"
                                    "10"
                                    "1"
                                    "00000"
                                    "1111"
                                    "1"
                                    "00000"
                                    "1111"),
                   beacon)
            == 0);
    REQUIRE(std::string(beacon.id) == id);

    // National: degrees and 2 minutes, south and west, a finer part
    const std::string national = "10" + binary(0, 10) + "1111" + binary(7, 18)
                               + "1" + binary(33, 7) + binary(25, 5) + "1"
                               + binary(70, 8) + binary(0, 5);
    REQUIRE(decode(message(national, "110"
                                     "1"
                                     "10"
                                     "1"
                                     "01"
                                     "0011"
                                     "0"
                                     "00"
                                     "0101"
                                     "000000"),
                   beacon)
            == 0);
    // 33 50 + 1 min 12 s, 70 00 - 20 s
    REQUIRE(labs(beacon.latitude + 33853333) <= 1);
    REQUIRE(labs(beacon.longitude + 69994444) <= 1);

    // Return link: half degrees
    const std::string link = "10" + binary(0, 10)
                           + "1101"
                             "11"
                           + binary(0, 24) + "0" + binary(101, 8) + "0"
                           + binary(29, 9);
    REQUIRE(decode(message(link, "10"
                                 "000000"
                                 "0"
                                 "0101"
                                 "0000"
                                 "1"
                                 "0001"
                                 "0000"),
                   beacon)
            == 0);
    REQUIRE(labs(beacon.latitude - 50416666) <= 1);
    REQUIRE(labs(beacon.longitude - 14516666) <= 1);
}

TEST_CASE("Beacon errors are corrected", "[beacon406]")
{
    const std::string good = located();
    struct beacon406 beacon;

    for (size_t a = 0; a < 82; a++) {
        for (size_t b = a; b < 82; b++) {
            std::string bits = good;
            bits[a] ^= 1;
            if (b != a)
                bits[b] ^= 1;
            REQUIRE(decode(bits, beacon) == 0);
            REQUIRE(labs(beacon.latitude - 43533333) <= 1);
        }
    }

    // Three in the first part are refused; the second part only loses the
    // finer position
    std::string bits = good;
    for (const size_t bit : { 3, 30, 60 })
        bits[bit] ^= 1;
    REQUIRE(decode(bits, beacon) == -EBADMSG);
    bits = good;
    for (const size_t bit : { 84, 90, 91, 100, 111 })
        bits[bit] ^= 1;
    REQUIRE(decode(bits, beacon) == 0);
    REQUIRE(beacon.latitude == 43500000);
}

TEST_CASE("Beacon received behind an FM discriminator", "[beacon406]")
{
    std::vector<Channel> channels(1);
    channels.push_back({ 0.0, 3000.0, 400.0, 0.0, 2.0, 0.0 });
    channels.push_back({ 0.0, 0.0, 404.0, 20.0, 2.0, 0.0 });
    channels.push_back({ 0.0, 0.0, 396.0, 20.0, 2.0, 0.0 });
    channels.push_back({ 0.0, -3000.0, 400.0, 100.0, 5.0, 0.0 });
    channels.push_back({ 0.0, 1000.0, 400.0, 20.0, -2.0, 0.0 });
    channels.push_back({ 0.0, 0.0, 400.0, 20.0, 0.3, 0.0 });
    // 96 kHz of noise 6 dB below the carrier: 56 dBHz
    channels.push_back({ 0.35, 1000.0, 400.0, 20.0, 2.0, 0.5 });

    for (const Channel &channel : channels) {
        INFO(channel.noise << " " << channel.offset << " " << channel.baud
                           << " " << channel.highPass << " " << channel.level);
        auto heard = receive(receiveFm(located(), channel));
        REQUIRE(heard.size() == 1);
        REQUIRE(describe(heard[0]).find("TEST beacon") == 0);
        REQUIRE(labs(heard[0].latitude - 43533333) <= 1);

        // The other synchronisation makes any message a test
        heard = receive(receiveFm(SHORT, channel, false));
        REQUIRE(heard.size() == 1);
        REQUIRE_FALSE(heard[0].test);
        heard = receive(receiveFm(SHORT, channel, true));
        REQUIRE(heard.size() == 1);
        REQUIRE(heard[0].test);
    }
}

TEST_CASE("Beacon of the generator", "[beacon406][signals]")
{
    auto heard = receive(readSignal("beacon_location.wav"));
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].test);
    REQUIRE(describe(heard[0]).find(", country 0, 50 05.0N 14 25.0E") > 0);
    REQUIRE(labs(heard[0].latitude - 50083333) < 600);
    REQUIRE(labs(heard[0].longitude - 14416667) < 600);

    heard = receive(readSignal("beacon_user.wav"));
    REQUIRE(heard.size() == 1);
    REQUIRE(heard[0].test);
    REQUIRE_FALSE(heard[0].hasPosition);
}

TEST_CASE("Beacon false alarms", "[beacon406]")
{
    // An hour of noise; no text for any bits is too long
    std::mt19937 rng(406);
    std::normal_distribution<float> normal(0.0f, 5000.0f);
    auto receiver = std::make_unique<Beacon406Receiver>();
    std::vector<int16_t> block(2400);
    int heard = 0;
    for (int i = 0; i < 36000; i++) {
        for (int16_t &sample : block)
            sample = static_cast<int16_t>(normal(rng));
        heard += receiver->update(block.data(), block.size()) ? 1 : 0;
    }
    REQUIRE(heard == 0);

    struct beacon406 beacon;
    for (int i = 0; i < 20000; i++) {
        std::string first;
        std::string second;
        for (int bit = 0; bit < 61; bit++)
            first += (rng() & 1) ? '1' : '0';
        for (int bit = 0; bit < 26; bit++)
            second += (rng() & 1) ? '1' : '0';
        REQUIRE(decode(message(first, second), beacon) == 0);
        REQUIRE(describe(beacon).size() < 67);
    }
}

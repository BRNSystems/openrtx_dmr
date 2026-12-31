/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "core/crc.h"
#include "core/reed_solomon.h"
#include "core/utils.h"
#include "protocols/data/Rs41Demodulator.hpp"
#include "protocols/data/rs41.h"

/*
 * A frame received from an encrypted RS41-SGM, without the mask: example data
 * of https://github.com/bazjo/RS41_Decoding.
 */
static const char *const RECEIVED =
    "8635f44093df1a6095b96c8eeb82a326430005451e1aac83871d4fd272cfdd8b"
    "8ee89fab6635f629715aaa156f92fd197a3b64ac2e8780330f7928d7184e3531"
    "34303130321a00000100031300002d00073232ffff63ed60020700f6f6c4011a"
    "640000097e80a7366593b77345b69166bccb3b86dce8ece8bbc0c04d8e1e85b7"
    "999fd5b0fca0daf53f375ff39f8722a5a8f8eb4464931055fa19fa53a330c344"
    "ef5a96a667b4c810fc08a635afa13a20f5647387f169d764dbd87a98cea0a669"
    "4fe1dd95998344252cee9bc676ae096c4377a944434b2b2f9ac3952e75b21556"
    "640190598a914aa9c5fbfbc26dc296d04ac74525a3766356f42b5f0f0b0db825"
    "1021e4a9cd99b291f4c63f5a78c0b0cd762c0000000000000000000000000000"
    "000000000000000000000000000000000000000000000000000000000000789a";

/*
 * Position block of the same source, RS41-SGP.md, with its decoded values:
 * ECEF 397732360, 66171030, 493706742 cm, velocity -692, -2673, 55 cm/s, 13
 * satellites. The latitude and so on below were computed from them in double
 * precision with an iterative formula.
 */
static constexpr std::array<uint8_t, 21> POSITION = {
    0x08, 0xEA, 0xB4, 0x17, 0x96, 0xB0, 0xF1, 0x03, 0xF6, 0x5D, 0x6D,
    0x1D, 0x4C, 0xFD, 0x8F, 0xF5, 0x37, 0x00, 0x0D, 0x00, 0x00,
};

using Frame = std::vector<uint8_t>;

static Frame receivedFrame()
{
    const std::string text(RECEIVED);
    Frame frame;
    for (size_t i = 0; i < text.size(); i += 2)
        frame.push_back(
            static_cast<uint8_t>(std::stoul(text.substr(i, 2), nullptr, 16)));
    return frame;
}

static void addBlock(Frame &frame, const uint8_t id, const uint8_t *data,
                     const size_t size)
{
    uint8_t crc[2];
    putLe16(crc, crc_ccittUpdate(0xFFFF, data, size));
    frame.push_back(id);
    frame.push_back(static_cast<uint8_t>(size));
    frame.insert(frame.end(), data, data + size);
    frame.insert(frame.end(), crc, crc + 2);
}

/*
 * A frame with a serial number and the position above, not masked.
 */
static Frame makeFrame(const size_t length)
{
    Frame frame(RS41_BLOCKS_OFFSET);
    std::array<uint8_t, 40> status = { 0x03, 0x1E };
    memcpy(&status[2], "P2740387", 8);
    status[10] = 26;
    status[13] = 0x03;
    addBlock(frame, RS41_BLOCK_STATUS, status.data(), status.size());
    addBlock(frame, RS41_BLOCK_GPSPOS, POSITION.data(), POSITION.size());
    while ((length - frame.size()) > 4) {
        const std::array<uint8_t, 255> empty = {};
        addBlock(frame, 0x76, empty.data(),
                 std::min<size_t>(255, length - frame.size() - 4));
    }
    frame.resize(length);

    memcpy(frame.data(), rs41_header, RS41_HEADER_BYTES);
    rs41_mask(frame.data(), RS41_HEADER_BYTES);
    frame[RS41_TYPE_OFFSET] = (length == RS41_LONG_BYTES) ? 0xF0 : 0x0F;
    for (size_t word = 0; word < 2; word++) {
        Frame data;
        for (size_t i = RS41_TYPE_OFFSET + word; i < length; i += 2)
            data.insert(data.begin(), frame[i]);
        std::array<uint8_t, RS41_PARITY_BYTES> parity;
        rs_encode(data.data(), data.size(), parity.data(), parity.size(), 0, 0);
        std::reverse(parity.begin(), parity.end());
        std::copy(parity.begin(), parity.end(),
                  frame.begin() + RS41_PARITY_OFFSET
                      + (word * RS41_PARITY_BYTES));
    }

    return frame;
}

static void requirePosition(const struct sondeData &data)
{
    REQUIRE(data.hasPosition == 1);
    REQUIRE(abs(data.latitude - 50950408) < 50);
    REQUIRE(abs(data.longitude - 9445825) < 50);
    REQUIRE(abs(data.altitude - 9009) < 6);
    REQUIRE(abs(data.climb + 664) <= 2);
    REQUIRE(abs(data.speed - 2681) <= 2);
    REQUIRE(abs(data.heading - 289) <= 1);
    REQUIRE(data.satellites == 13);
}

/*
 * Baseband of masked frames, each after the preamble, with noise around.
 *
 * @param noise: standard deviation of the noise; the signal is 4000.
 * @param offset: of the carrier, in the same units.
 * @param perBit: samples per bit, 5 for a perfect clock.
 */
static std::vector<int16_t> baseband(const std::vector<Frame> &frames,
                                     const float noise, const float offset,
                                     const bool inverted, const float perBit)
{
    static constexpr size_t OVERSAMPLING = 8;
    std::mt19937 rng(41);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    std::vector<float> levels;

    for (const Frame &frame : frames) {
        for (size_t i = 0; i < 300; i++)
            levels.push_back(normal(rng));
        for (size_t i = 0; i < 320; i++)
            levels.push_back((i % 2) ? 1.0f : -1.0f);
        for (const uint8_t byte : frame) {
            for (size_t bit = 0; bit < 8; bit++)
                levels.push_back(((byte >> bit) & 1) ? 1.0f : -1.0f);
        }
    }
    levels.insert(levels.end(), 100, 0.0f);

    // Averaged over one bit around the sample: a soft NRZ signal
    std::vector<int16_t> samples;
    for (size_t n = 0; ((n / perBit) + 2) < levels.size(); n++) {
        float sum = 0.0f;
        for (size_t k = 0; k < OVERSAMPLING; k++) {
            const float at = (n / perBit)
                           + (static_cast<float>(k) / OVERSAMPLING * 0.9f);
            sum += levels[static_cast<size_t>(at)];
        }
        const float value = (sum / OVERSAMPLING * 4000.0f) + offset
                          + (noise * normal(rng));
        samples.push_back(static_cast<int16_t>(inverted ? -value : value));
    }

    return samples;
}

static std::vector<struct sondeData> receive(const std::vector<int16_t> &in)
{
    static constexpr size_t BLOCK = 480;
    auto demodulator = std::make_unique<Rs41Demodulator>();
    std::vector<struct sondeData> heard;
    struct sondeData data;

    for (size_t pos = 0; pos < in.size(); pos += BLOCK) {
        if (demodulator->update(&in[pos], std::min(BLOCK, in.size() - pos),
                                &data))
            heard.push_back(data);
    }

    return heard;
}

TEST_CASE("RS41 frame received from an encrypted sonde", "[rs41]")
{
    Frame frame = receivedFrame();
    struct sondeData data;

    REQUIRE(frame.size() == RS41_FRAME_BYTES);
    rs41_mask(frame.data(), frame.size());
    REQUIRE(memcmp(frame.data(), rs41_header, RS41_HEADER_BYTES) == 0);
    REQUIRE(rs41_frameLength(frame[RS41_TYPE_OFFSET]) == RS41_FRAME_BYTES);

    // Twelve wrong bytes in each code word, in the data and the parity
    for (size_t i = 0; i < 24; i++)
        frame[(i < 4) ? (20 + (i * 8)) : (58 + i)] ^= 0x5A;

    REQUIRE(rs41_decode(frame.data(), frame.size(), &data) == 0);
    REQUIRE(std::string(data.serial) == "N5140102");
    REQUIRE(data.number == 6359);
    REQUIRE(data.battery == 26);
    REQUIRE(data.encrypted == 1);
    REQUIRE(data.hasPosition == 0);

    // The code is laid out as the sender does it: the frame is as before
    const Frame original = receivedFrame();
    REQUIRE(std::equal(original.begin() + RS41_TYPE_OFFSET, original.end(),
                       frame.begin() + RS41_TYPE_OFFSET));
}

TEST_CASE("RS41 position", "[rs41]")
{
    for (const size_t length : { RS41_FRAME_BYTES, RS41_LONG_BYTES }) {
        Frame frame = makeFrame(length);
        struct sondeData data;

        rs41_mask(frame.data(), length);
        REQUIRE(rs41_frameLength(frame[RS41_TYPE_OFFSET]) == length);
        REQUIRE(rs41_decode(frame.data(), length, &data) == 0);
        REQUIRE(std::string(data.serial) == "P2740387");
        REQUIRE(data.number == 7683);
        REQUIRE(data.inFlight == 1);
        REQUIRE(data.falling == 1);
        REQUIRE(data.encrypted == 0);
        requirePosition(data);
    }
}

TEST_CASE("RS41 places all around the earth", "[rs41]")
{
    static constexpr double A = 6378137.0;
    static constexpr double E2 = 0.00669437999014;
    static constexpr double RAD = 3.14159265358979 / 180.0;
    const int16_t still[3] = { 0, 0, 0 };

    for (int lat = -90; lat <= 90; lat += 15) {
        for (int lon = -165; lon <= 180; lon += 15) {
            const double s = sin(lat * RAD);
            const double c = cos(lat * RAD);
            const double n = A / sqrt(1.0 - (E2 * s * s));
            const double h = 35000.0;
            const int32_t ecef[3] = {
                static_cast<int32_t>((n + h) * c * cos(lon * RAD) * 100.0),
                static_cast<int32_t>((n + h) * c * sin(lon * RAD) * 100.0),
                static_cast<int32_t>(((n * (1.0 - E2)) + h) * s * 100.0),
            };
            struct sondeData data;
            REQUIRE(rs41_setPosition(ecef, still, &data));
            REQUIRE(abs(data.latitude - (lat * 1000000)) < 50);
            REQUIRE(abs(data.altitude - 35000) < 6);
            if (abs(lat) != 90)
                REQUIRE(abs(data.longitude - (lon * 1000000)) < 50);
        }
    }

    const int32_t centre[3] = { 0, 0, 0 };
    struct sondeData data;
    REQUIRE_FALSE(rs41_setPosition(centre, still, &data));
    REQUIRE(data.hasPosition == 0);
}

TEST_CASE("RS41 frame with too many errors", "[rs41]")
{
    Frame frame = makeFrame(RS41_FRAME_BYTES);
    struct sondeData data;

    rs41_mask(frame.data(), frame.size());
    for (size_t i = 110; i < 200; i++)
        frame[i] ^= 0xFF;

    // The block with the serial number is whole, the position is not
    REQUIRE(rs41_decode(frame.data(), frame.size(), &data) == 0);
    REQUIRE(std::string(data.serial) == "P2740387");
    REQUIRE(data.hasPosition == 0);

    frame = makeFrame(RS41_FRAME_BYTES);
    rs41_mask(frame.data(), frame.size());
    for (size_t i = 60; i < 200; i++)
        frame[i] ^= 0xFF;
    REQUIRE(rs41_decode(frame.data(), frame.size(), &data) == -EBADMSG);
    REQUIRE(rs41_decode(frame.data(), 100, &data) == -EINVAL);
}

TEST_CASE("RS41 baseband", "[rs41]")
{
    std::vector<Frame> frames;
    for (const size_t length :
         { RS41_FRAME_BYTES, RS41_LONG_BYTES, RS41_FRAME_BYTES }) {
        frames.push_back(makeFrame(length));
        rs41_mask(frames.back().data(), length);
    }

    for (const bool inverted : { false, true }) {
        for (const float perBit : { 5.0f, 5.0003f, 4.9997f }) {
            const auto heard =
                receive(baseband(frames, 900.0f, 1500.0f, inverted, perBit));
            CAPTURE(inverted, perBit);
            REQUIRE(heard.size() == frames.size());
            for (const struct sondeData &data : heard) {
                REQUIRE(std::string(data.serial) == "P2740387");
                requirePosition(data);
            }
        }
    }
}

TEST_CASE("RS41 hears nothing in noise", "[rs41]")
{
    std::mt19937 rng(7);
    std::normal_distribution<float> normal(0.0f, 5000.0f);
    std::vector<int16_t> noise(60 * Rs41Demodulator::SAMPLE_RATE);
    for (int16_t &sample : noise)
        sample = static_cast<int16_t>(
            std::max(-32000.0f, std::min(32000.0f, normal(rng))));

    REQUIRE(receive(noise).empty());
}

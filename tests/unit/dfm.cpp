/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "protocols/data/DfmReceiver.hpp"
#include "protocols/data/dfm.h"
#include "signal_file.hpp"

/*
 * The frame that J. Frielingsdorf decodes step by step in appendix A of his
 * thesis (docs/specs/radiosonde.md), without the header.
 */
static const std::string EXAMPLE =
    "01101100101110001010010100101101000111000010010100001100"
    "0100110100000011110000000001110111000011000100100000100001100000110110011000"
    "0110111100000000100001000001"
    "0010010001110010011010101000010110100010001001010011010010010100000100000011"
    "0001111011101110111111110101";

static std::vector<uint8_t> pack(const std::string &bits)
{
    std::vector<uint8_t> bytes((bits.size() + 7) / 8);
    for (size_t i = 0; i < bits.size(); i++)
        bytes[i / 8] |= (bits[i] == '1') ? (0x80 >> (i % 8)) : 0;
    return bytes;
}

/*
 * Frame with this sensor block and these data blocks and no errors.
 */
static struct dfmFrame makeFrame(const uint32_t sensor, const uint64_t first,
                                 const uint64_t second)
{
    struct dfmFrame frame;
    memset(&frame, 0, sizeof(frame));
    frame.sensor = sensor;
    frame.fixes[0] = first;
    frame.fixes[1] = second;
    frame.sensorValid = frame.fixValid[0] = frame.fixValid[1] = true;
    return frame;
}

static std::vector<struct sondeData>
receive(const std::vector<int16_t> &samples, const float gain = 1.0f,
        const float noise = 0.0f, const float offset = 0.0f)
{
    static constexpr size_t BLOCK = 480;
    std::mt19937 rng(2500);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    auto receiver = std::make_unique<DfmReceiver>();
    std::vector<struct sondeData> heard;
    struct sondeData data;

    REQUIRE(sizeof(DfmReceiver) < 1100);
    std::vector<int16_t> block(BLOCK);
    for (size_t pos = 0; (pos + BLOCK) <= samples.size(); pos += BLOCK) {
        for (size_t i = 0; i < BLOCK; i++)
            block[i] = static_cast<int16_t>((samples[pos + i] * gain)
                                            + (noise * normal(rng)) + offset);
        if (receiver->update(block.data(), BLOCK, &data))
            heard.push_back(data);
    }
    return heard;
}

TEST_CASE("DFM frame of the description", "[dfm]")
{
    struct dfmFrame frame;
    REQUIRE(EXAMPLE.size() == DFM_FRAME_BITS);
    REQUIRE(dfm_decode(pack(EXAMPLE).data(), &frame) == 0);
    REQUIRE(frame.errors == 0);
    REQUIRE(frame.sensorValid);
    REQUIRE(frame.sensor == 0x1CB4ED0);
    REQUIRE(frame.fixValid[0]);
    REQUIRE(frame.fixes[0] == 0x1E66DA2B00002);
    REQUIRE(frame.fixValid[1]);
    REQUIRE(frame.fixes[1] == 0x04834E343C8D3);

    // Any wrong bit is corrected
    for (size_t bit = 0; bit < DFM_FRAME_BITS; bit++) {
        std::string bits = EXAMPLE;
        bits[bit] ^= 1;
        REQUIRE(dfm_decode(pack(bits).data(), &frame) == 0);
        REQUIRE(frame.errors == 1);
        REQUIRE(frame.sensor == 0x1CB4ED0);
        REQUIRE(frame.fixes[0] == 0x1E66DA2B00002);
        REQUIRE(frame.fixes[1] == 0x04834E343C8D3);
    }

    // Two in the same code word are found: only that block is lost
    std::string bits = EXAMPLE;
    bits[56] ^= 1;
    bits[56 + 13] ^= 1;
    REQUIRE(dfm_decode(pack(bits).data(), &frame) == 0);
    REQUIRE(frame.sensorValid);
    REQUIRE_FALSE(frame.fixValid[0]);
    REQUIRE(frame.fixValid[1]);
}

TEST_CASE("DFM report from its blocks", "[dfm]")
{
    struct dfmTracker tracker;
    struct sondeData data;
    memset(&tracker, 0, sizeof(tracker));

    // Data blocks of the log in the thesis, the sensors those of a DFM-09
    const uint64_t place[] = { 0x000002F302040, 0x8003248403E81,
                               0x1E66D86300002, 0x048354BB2B7B3,
                               0x000059AF00004, 0x7E33503A07008 };
    const auto second = [&](const uint32_t a, const uint32_t b,
                            const uint32_t c) {
        const struct dfmFrame one = makeFrame(a, place[0], place[1]);
        const struct dfmFrame two = makeFrame(b, place[2], place[3]);
        const struct dfmFrame three = makeFrame(c, place[4], place[5]);
        REQUIRE_FALSE(dfm_track(&tracker, &one, &data));
        REQUIRE_FALSE(dfm_track(&tracker, &two, &data));
        return dfm_track(&tracker, &three, &data);
    };

    REQUIRE_FALSE(second(0x0C9C081, 0x1B6F64C, 0x6324695));
    REQUIRE_FALSE(second(0x0C9C081, 0x1B6F64C, 0xAC00070));
    REQUIRE_FALSE(second(0x0C9C081, 0x1B6F64C, 0x3C6765D));
    REQUIRE(second(0x0C9C081, 0x1B6F64C, 0xACDB131));
    REQUIRE(std::string(data.serial) == "514835");
    REQUIRE(data.make == SONDE_DFM);
    REQUIRE(data.hasPosition);
    REQUIRE(data.latitude == 51005654);
    REQUIRE(data.longitude == 7571577);
    REQUIRE(data.altitude == 229);
    REQUIRE(data.heading == 111);
    REQUIRE(data.speed == 0);
    REQUIRE(data.climb == 0);
    REQUIRE(data.number == 0xF3);

    // The satellites came after the first report
    REQUIRE(second(0x0C9C081, 0x1B6F64C, 0x3C6765D));
    REQUIRE(data.satellites == 7);

    // A lost block: no report with parts of two seconds
    struct dfmFrame frame = makeFrame(0x0C9C081, place[2], place[3]);
    frame.fixValid[1] = false;
    REQUIRE_FALSE(dfm_track(&tracker, &frame, &data));
    frame = makeFrame(0x0C9C081, place[4], place[5]);
    REQUIRE_FALSE(dfm_track(&tracker, &frame, &data));
}

TEST_CASE("DFM serial numbers", "[dfm]")
{
    const uint64_t lat = 0x1E66D86300002;
    const uint64_t lon = 0x048354BB2B7B3;
    const uint64_t height = 0x000059AF00004;
    struct sondeData data;

    const auto serial = [&](const std::vector<uint32_t> &sensors) {
        struct dfmTracker tracker;
        memset(&tracker, 0, sizeof(tracker));
        for (const uint32_t sensor : sensors) {
            struct dfmFrame frame = makeFrame(sensor, 0xF, 0xF);
            REQUIRE_FALSE(dfm_track(&tracker, &frame, &data));
        }
        for (int i = 0; i < 100; i++) {
            struct dfmFrame frame = makeFrame(0x0123450, lat, lon);
            REQUIRE_FALSE(dfm_track(&tracker, &frame, &data));
            frame = makeFrame(0x1123450, height, 0xF);
            if (dfm_track(&tracker, &frame, &data))
                return std::string(data.serial) + " " + std::to_string(i);
        }
        return std::string();
    };

    // The examples of the two descriptions
    REQUIRE(serial({ 0x6324695, 0x3123450, 0x6324695 }) == "324695 0");
    REQUIRE(serial({ 0xACDB131, 0xAC00070 }) == "514835 0");
    REQUIRE(serial({ 0x7001040, 0x7004C61 }) == "17040582 0");
    // Not yet sure, or none at all: after half a minute without it
    REQUIRE(serial({ 0x6324695 }) == "DFM 30");
    REQUIRE(serial({ 0x7001040 }) == "DFM 30");
    REQUIRE(serial({ 0x7001040, 0xAC00070, 0x7004C61 }) == "DFM 30");
    REQUIRE(serial({}) == "DFM 30");
}

TEST_CASE("DFM of the generator", "[dfm][signals]")
{
    const std::vector<int16_t> dfm09 = readSignal("dfm09.wav");

    // Any polarity, level, offset, and noise
    for (const float gain : { 0.5f, -0.5f, 0.02f }) {
        const auto heard = receive(dfm09, gain, 0.0f, -300.0f);
        REQUIRE(heard.size() >= 2);
        REQUIRE(std::string(heard.back().serial) == "123456");
        REQUIRE(heard.back().hasPosition);
        REQUIRE(heard.back().latitude == 50083300);
        REQUIRE(heard.back().longitude == 14416700);
        REQUIRE(heard.back().climb == 500);
        REQUIRE(heard.back().altitude >= 1030);
    }
    REQUIRE(receive(dfm09, 0.3f, 5000.0f).size() >= 2);

    // 0.5 % off: more than any crystal
    std::vector<int16_t> slow;
    for (double pos = 0.0; pos < (dfm09.size() - 2); pos += 0.995) {
        const size_t i = static_cast<size_t>(pos);
        slow.push_back(static_cast<int16_t>(
            dfm09[i] + ((dfm09[i + 1] - dfm09[i]) * (pos - i))));
    }
    REQUIRE(receive(slow, 0.5f).size() >= 2);

    const auto heard = receive(readSignal("dfm06.wav"), 0.5f);
    REQUIRE(heard.size() >= 2);
    REQUIRE(std::string(heard.back().serial) == "324695");
}

TEST_CASE("DFM false alarms", "[dfm]")
{
    // Half an hour of noise
    std::mt19937 rng(1250);
    std::normal_distribution<float> normal(0.0f, 5000.0f);
    auto receiver = std::make_unique<DfmReceiver>();
    std::vector<int16_t> block(2400);
    struct sondeData data;
    for (int i = 0; i < 18000; i++) {
        for (int16_t &sample : block)
            sample = static_cast<int16_t>(normal(rng));
        REQUIRE_FALSE(receiver->update(block.data(), block.size(), &data));
        REQUIRE_FALSE(receiver->isLocked());
    }
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/crc.h"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/SmsPacket.hpp"

using namespace M17;

using frameArray = std::array<PacketFrame, SmsPacket::MAX_FRAMES>;

/**
 * Feed frames to a receiver; return true if the last completed a message.
 */
static bool feed(SmsPacket &rx, const frameArray &frames, const size_t count)
{
    bool done = false;

    for (size_t i = 0; i < count; i++)
        done = rx.addFrame(frames[i]);

    return done;
}

TEST_CASE("M17 CRC matches the specification test vectors", "[m17][sms]")
{
    REQUIRE(crc_m17("", 0) == 0xFFFF);
    REQUIRE(crc_m17("A", 1) == 0x206E);
    REQUIRE(crc_m17("123456789", 9) == 0x772B);
}

TEST_CASE("M17 SMS packet layout follows the specification", "[m17][sms]")
{
    SmsPacket tx;
    frameArray frames;
    static const char TEXT[] = "Hello M17";

    REQUIRE(tx.encode(TEXT, frames) == 1);

    // Protocol 0x05, the text, its null byte, then the CRC, big endian
    const PacketFrame &f = frames[0];
    const size_t textLen = strlen(TEXT);
    REQUIRE(f[0] == 0x05);
    REQUIRE(memcmp(f.data() + 1, TEXT, textLen) == 0);
    REQUIRE(f[1 + textLen] == 0x00);

    uint16_t crc = crc_m17(f.data(), textLen + 2);
    REQUIRE(f[textLen + 2] == (crc >> 8));
    REQUIRE(f[textLen + 3] == (crc & 0xFF));
    for (size_t i = textLen + 4; i < PacketFrame::DATA_SIZE; i++)
        REQUIRE(f[i] == 0x00);

    // A single frame: EOF, counter the number of valid bytes
    REQUIRE(f.isEof());
    REQUIRE(f.getCounter() == textLen + 4);
}

TEST_CASE("M17 SMS spans frames and is reassembled", "[m17][sms]")
{
    SmsPacket tx;
    SmsPacket rx;
    frameArray frames;

    SECTION("Two full frames: the last counts 25 bytes")
    {
        std::string text(46, 'x'); // 1 + 46 + 1 + 2 = 50 bytes
        REQUIRE(tx.encode(text.c_str(), frames) == 2);
        REQUIRE(frames[0].isEof() == false);
        REQUIRE(frames[0].getCounter() == 0);
        REQUIRE(frames[1].isEof());
        REQUIRE(frames[1].getCounter() == PacketFrame::DATA_SIZE);
        REQUIRE(feed(rx, frames, 2));
        REQUIRE(std::string(rx.text()) == text);
    }

    SECTION("Longest text")
    {
        std::string text(SmsPacket::TEXT_MAX, 'M');
        size_t count = tx.encode(text.c_str(), frames);
        REQUIRE(count == SmsPacket::MAX_FRAMES);
        REQUIRE(feed(rx, frames, count));
        REQUIRE(std::string(rx.text()) == text);
    }

    SECTION("Empty and too long texts are refused")
    {
        std::string text(SmsPacket::TEXT_MAX + 1, 'M');
        REQUIRE(tx.encode("", frames) == 0);
        REQUIRE(tx.encode(text.c_str(), frames) == 0);
    }
}

TEST_CASE("M17 SMS survives the air interface", "[m17][sms]")
{
    SmsPacket tx;
    SmsPacket rx;
    FrameEncoder encoder;
    FrameDecoder decoder;
    frameArray frames;
    static const char TEXT[] = "CQ CQ de OM1ABC, on 433.475 M17";

    size_t count = tx.encode(TEXT, frames);
    REQUIRE(count == 2);

    bool done = false;
    for (size_t i = 0; i < count; i++) {
        frame_t air;
        encoder.encodePacketFrame(frames[i], air);
        REQUIRE(decoder.decodeFrame(air) == FrameType::PACKET);
        done = rx.addFrame(decoder.getPacketFrame());
    }

    REQUIRE(done);
    REQUIRE(std::string(rx.text()) == TEXT);
}

TEST_CASE("M17 SMS rejects damaged and other packets", "[m17][sms]")
{
    SmsPacket tx;
    SmsPacket rx;
    frameArray frames;
    std::string text(40, 'y');

    size_t count = tx.encode(text.c_str(), frames);
    REQUIRE(count == 2);

    SECTION("A bit error fails the CRC")
    {
        frames[1][3] ^= 0x01;
        REQUIRE(feed(rx, frames, count) == false);
    }

    SECTION("A missing frame drops the packet")
    {
        REQUIRE(rx.addFrame(frames[1]) == false);
    }

    SECTION("Another protocol is not a text message")
    {
        PacketFrame raw;
        raw[0] = 0x00; // RAW
        raw[1] = 'h';
        raw[2] = 0x00;
        uint16_t crc = crc_m17(raw.data(), 3);
        raw[3] = crc >> 8;
        raw[4] = crc & 0xFF;
        raw.setEof(true);
        raw.setCounter(5);
        REQUIRE(rx.addFrame(raw) == false);
    }

    SECTION("A frame after a damaged packet starts afresh")
    {
        frames[0][2] ^= 0x80;
        REQUIRE(feed(rx, frames, count) == false);
        frames[0][2] ^= 0x80;
        REQUIRE(feed(rx, frames, count));
    }
}

TEST_CASE("M17 SMS turns other characters into '?'", "[m17][sms]")
{
    SmsPacket tx;
    SmsPacket rx;
    frameArray frames;

    // "café" in UTF-8: one '?' for the two bytes of the e acute
    REQUIRE(tx.encode("caf\xc3\xa9!", frames) == 1);
    REQUIRE(feed(rx, frames, 1));
    REQUIRE(std::string(rx.text()) == "caf?!");
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>

#include "protocols/M17/Golay.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/YSF/Coding.hpp"
#include "protocols/YSF/FrameDecoder.hpp"
#include "protocols/YSF/FrameEncoder.hpp"

using namespace YSF;

/*
 * Silence, as a DMR AMBE+2 frame and as the voice channel of a YSF V/D mode 2
 * block, from MMDVM_CM (https://github.com/nostar/MMDVM_CM,
 * YSF2DMR/ModeConv.cpp, DMR_SILENCE and YSF_SILENCE).
 */
static constexpr ambe_t DMR_SILENCE = {
    0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B,
};
static constexpr std::array<uint8_t, 13> YSF_SILENCE = {
    0x7B, 0xB2, 0x8E, 0x43, 0x36, 0xE4, 0xA2,
    0x39, 0x78, 0x49, 0x33, 0x68, 0x33,
};

static constexpr size_t VOICE_BITS = 104;

/*
 * Bit offset of the voice channel of payload block 0.
 */
static constexpr size_t VOICE_OFFSET = (PAYLOAD_OFFSET * 8) + 40;

/*
 * A DMR AMBE+2 frame of random vocoder bits, its FEC valid, as a vocoder
 * makes it.
 */
static ambe_t randomAmbe(std::mt19937 &rng)
{
    frame_t frame = {};
    ambe_t ambe;

    // Random voice channel bits, read back as a DMR frame
    for (size_t i = 0; i < 13; i++)
        frame[(VOICE_OFFSET / 8) + i] = rng() & 0xFF;
    Coding::decodeVoice(frame, 0, ambe);
    return ambe;
}

static std::string callsign(const callsign_t &call)
{
    return std::string(call.begin(), call.end());
}

TEST_CASE("YSF voice channel matches MMDVM_CM", "[ysf]")
{
    frame_t frame = {};
    ambe_t ambe;

    Coding::encodeVoice(frame, 0, DMR_SILENCE);

    std::array<uint8_t, 13> vch = {};
    for (size_t i = 0; i < VOICE_BITS; i++)
        M17::setBit(vch, i, M17::getBit(frame, VOICE_OFFSET + i));
    REQUIRE(vch == YSF_SILENCE);

    REQUIRE(Coding::decodeVoice(frame, 0, ambe) == 0);
    REQUIRE(ambe == DMR_SILENCE);
}

TEST_CASE("YSF AMBE+2 scrambling", "[ysf]")
{
    // First entries of the PRNG_TABLE of MMDVM_CM, shifted to 23 bits
    REQUIRE(Coding::ambeScrambling(0) == (0x42CC47 >> 1));
    REQUIRE(Coding::ambeScrambling(1) == (0x19D6FE >> 1));
    REQUIRE(Coding::ambeScrambling(2) == (0x304729 >> 1));
}

TEST_CASE("YSF voice frames round trip", "[ysf]")
{
    std::mt19937 rng(17);
    FrameEncoder encoder;
    FrameDecoder decoder;
    std::array<ambe_t, BLOCKS> voice;
    frame_t frame;

    encoder.reset("OM1ABC", "ALL", 0);

    for (size_t n = 0; n < 9; n++) {
        for (auto &ambe : voice)
            ambe = randomAmbe(rng);

        encoder.encodeVoice(frame, voice);
        REQUIRE(std::equal(SYNC_WORD.begin(), SYNC_WORD.end(), frame.begin()));
        REQUIRE(decoder.decode(frame));
        REQUIRE(decoder.fich().frameType() == FrameType::COMMUNICATIONS);
        REQUIRE(decoder.fich().dataType() == DataType::VD_MODE2);
        REQUIRE(decoder.fich().frameNumber() == (n % 7));
        REQUIRE(decoder.fich().frameTotal() == 6);

        for (size_t i = 0; i < BLOCKS; i++) {
            ambe_t ambe;
            REQUIRE(decoder.decodeVoice(frame, i, ambe) == 0);
            REQUIRE(ambe == voice[i]);
        }
    }

    // Destination in frame 0, source in frame 1
    REQUIRE(callsign(decoder.destination()) == "ALL       ");
    REQUIRE(callsign(decoder.source()) == "OM1ABC    ");
}

TEST_CASE("YSF header and terminator carry the callsigns", "[ysf]")
{
    FrameEncoder encoder;
    FrameDecoder decoder;
    frame_t frame;

    encoder.reset("OM1ABC", "ALL", 23);

    encoder.encodeHeader(frame);
    REQUIRE(decoder.decode(frame));
    REQUIRE(decoder.fich().frameType() == FrameType::HEADER);
    REQUIRE(decoder.fich().dgId() == 23);
    REQUIRE(callsign(decoder.source()) == "OM1ABC    ");
    REQUIRE(callsign(decoder.destination()) == "ALL       ");

    decoder.reset();
    encoder.encodeTerminator(frame);
    REQUIRE(decoder.decode(frame));
    REQUIRE(decoder.fich().frameType() == FrameType::TERMINATOR);
    REQUIRE(callsign(decoder.source()) == "OM1ABC    ");
}

TEST_CASE("YSF frames survive bit errors", "[ysf]")
{
    std::mt19937 rng(5);
    FrameEncoder encoder;
    FrameDecoder decoder;
    std::array<ambe_t, BLOCKS> voice;
    frame_t frame;

    for (auto &ambe : voice)
        ambe = randomAmbe(rng);

    encoder.reset("OM1ABC", "ALL", 0);
    encoder.encodeVoice(frame, voice);

    // A few scattered errors in the FICH (bits 40 to 239) and in the data
    // channel (the first 5 bytes of the blocks of 18 from byte 30)
    for (size_t bit : { 45, 90, 150, 200, 250, 538, 834 })
        frame[bit / 8] ^= 0x80 >> (bit % 8);

    // One error in each of the first triplets of every voice channel
    for (size_t block = 0; block < BLOCKS; block++) {
        size_t offset = ((PAYLOAD_OFFSET + (block * BLOCK_BYTES)) * 8) + 40;
        for (size_t t = 0; t < 10; t++) {
            size_t bit = offset + Coding::voicePosition(3 * t);
            frame[bit / 8] ^= 0x80 >> (bit % 8);
        }
    }

    REQUIRE(decoder.decode(frame));
    REQUIRE(decoder.fich().frameNumber() == 0);
    REQUIRE(callsign(decoder.destination()) == "ALL       ");

    for (size_t i = 0; i < BLOCKS; i++) {
        ambe_t ambe;
        REQUIRE(decoder.decodeVoice(frame, i, ambe) == 10);
        REQUIRE(ambe == voice[i]);
    }

    // Noise is not a frame
    for (auto &byte : frame)
        byte = rng() & 0xFF;
    REQUIRE_FALSE(decoder.decode(frame));
}

/*
 * Put a coded field of another frame into the second half of the payload
 * blocks, where a header has its CSD2.
 */
static void setCsd2(frame_t &frame, const frame_t &from)
{
    for (size_t i = 0; i < BLOCKS; i++)
        for (size_t j = 0; j < 9; j++)
            frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES) + 9 + j] =
                from[PAYLOAD_OFFSET + (i * BLOCK_BYTES) + j];
}

TEST_CASE("YSF station a call comes through", "[ysf]")
{
    FrameEncoder encoder;
    FrameDecoder decoder;
    frame_t frame;
    frame_t other;
    std::array<ambe_t, BLOCKS> voice;
    voice.fill(DMR_SILENCE);

    SECTION("header")
    {
        // CSD2 is coded as CSD1: two callsigns, DownLink and UpLink
        encoder.reset("UPLINK", "OK0DN", 0);
        encoder.encodeHeader(other);
        encoder.reset("OK1ABC", "ALL", 42);
        encoder.encodeHeader(frame);
        REQUIRE(decoder.decode(frame));
        REQUIRE(callsign(decoder.downlink()) == "          ");
        setCsd2(frame, other);
        REQUIRE(decoder.decode(frame));
        REQUIRE(callsign(decoder.downlink()) == "OK0DN     ");
        REQUIRE(callsign(decoder.source()) == "OK1ABC    ");
        REQUIRE(callsign(decoder.destination()) == "ALL       ");
        REQUIRE(decoder.fich().dgId() == 42);
    }

    SECTION("voice, frame number 2")
    {
        // The field of frame number 0, moved to number 2
        encoder.reset("OK1ABC", "OK0DN", 0);
        encoder.encodeVoice(other, voice);
        encoder.encodeVoice(frame, voice);
        encoder.encodeVoice(frame, voice);
        for (size_t i = 0; i < BLOCKS; i++)
            for (size_t j = 0; j < 5; j++)
                frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES) + j] =
                    other[PAYLOAD_OFFSET + (i * BLOCK_BYTES) + j];
        REQUIRE(decoder.decode(frame));
        REQUIRE(decoder.fich().frameNumber() == 2);
        REQUIRE(callsign(decoder.downlink()) == "OK0DN     ");
        REQUIRE(callsign(decoder.destination()) == "          ");
    }
}

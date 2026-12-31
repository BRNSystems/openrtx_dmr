/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "core/reed_solomon.h"
#include "protocols/data/ax25.h"
#include "protocols/data/fx25.h"
#include "protocols/data/il2p.h"

static constexpr size_t SAMPLES_PER_BIT = 20;
static constexpr size_t PREAMBLE = 40;

/*
 * Block received from a satellite with 7 wrong bytes, tag 01, from "AX.25 +
 * FEC = FX.25" (J. Langner).
 */
static const uint8_t RECORDED[] = {
    0x7e, 0x86, 0xa2, 0x40, 0x40, 0x40, 0x40, 0x60, 0x96, 0x88, 0x68, 0x90,
    0x84, 0x9e, 0x62, 0xa8, 0x8a, 0x98, 0x8a, 0x9a, 0x40, 0x61, 0x03, 0xf0,
    0xa5, 0xb2, 0xa6, 0x40, 0x64, 0x68, 0x62, 0x70, 0x66, 0x60, 0x40, 0x6c,
    0x6a, 0x6a, 0x66, 0x6a, 0x40, 0x60, 0x40, 0x66, 0x60, 0x40, 0x60, 0x40,
    0xcc, 0xcc, 0xc4, 0x70, 0x40, 0x60, 0xcc, 0x62, 0x70, 0x40, 0xcc, 0xcc,
    0xc8, 0x60, 0x40, 0x60, 0xc4, 0xc8, 0x60, 0x40, 0xcc, 0xcc, 0xcc, 0x62,
    0x40, 0x62, 0x64, 0x72, 0x70, 0x40, 0xcc, 0xca, 0x6e, 0x6a, 0x40, 0x60,
    0xcc, 0xc6, 0x60, 0x40, 0xcc, 0xcc, 0xca, 0xc2, 0x40, 0x62, 0x60, 0xc8,
    0x70, 0x40, 0xcc, 0xcc, 0xcc, 0x60, 0x40, 0x62, 0x62, 0x72, 0x60, 0x40,
    0x62, 0x66, 0x5c, 0x70, 0x40, 0x6a, 0x5c, 0x60, 0x40, 0x72, 0x5c, 0x72,
    0x40, 0x40, 0x5c, 0x62, 0x66, 0x40, 0x60, 0xdc, 0x63, 0x66, 0x40, 0x62,
    0x5c, 0x6e, 0x72, 0x40, 0x62, 0x62, 0x5c, 0x60, 0x6c, 0x40, 0x70, 0x5c,
    0x62, 0x72, 0x40, 0x70, 0x5c, 0x62, 0x72, 0x40, 0x68, 0x62, 0x40, 0x68,
    0x6a, 0x40, 0x68, 0x64, 0x40, 0x40, 0x6c, 0x64, 0xfd, 0xfc, 0xfc, 0xfc,
    0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc,
    0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc,
    0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc,
    0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc,
    0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc,
    0xff, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0xfc, 0x80,
    0x1d, 0x7e, 0xb6, 0x54, 0x80, 0x16, 0xda, 0x14, 0xf5, 0xf4, 0x4a, 0x17,
    0xbd, 0xa9, 0x6c,
};

/*
 * U-frame example of the IL2P specification, draft v0.6.
 */
static const uint8_t U_FRAME[] = {
    0x86, 0xA2, 0x40, 0x40, 0x40, 0x40, 0x60, 0x96,
    0x96, 0x68, 0x90, 0x8A, 0x94, 0xFF, 0x03, 0xF0,
};
static const uint8_t U_PACKET[] = {
    0x6A, 0xEA, 0x9C, 0xC2, 0x01, 0x11, 0xFC, 0x14, 0x1F, 0xDA,
    0x6E, 0xF2, 0x53, 0x91, 0xBD, 0x47, 0x6C, 0x54, 0x54,
};

struct received {
    struct ax25_address destination;
    struct ax25_address source;
    struct ax25_path path;
    std::string text;
};

static std::vector<uint8_t> makeFrame(const std::string &text, size_t *bits)
{
    const struct ax25_address destination = { { "APRS" }, 0, false };
    const struct ax25_address source = { { "N0CALL" }, 7, false };
    std::vector<uint8_t> frame(512);

    REQUIRE(ax25_encode_ui(&destination, &source, nullptr, 0,
                           (const uint8_t *)text.data(), text.size(),
                           frame.data(), frame.size(), bits));
    return frame;
}

/*
 * What goes to the modulator for a frame sent with FX.25.
 */
static std::vector<uint8_t> makeFx25(const std::string &text)
{
    size_t bits;
    const auto frame = makeFrame(text, &bits);
    uint8_t block[FX25_ENCODED_MAX];
    const int length = fx25_encode(frame.data(), bits, block, sizeof(block));
    REQUIRE(length > 0);

    std::vector<uint8_t> out(PREAMBLE, 0x7E);
    out.insert(out.end(), block, block + length);
    return out;
}

static std::vector<uint8_t> makeIl2p(const std::string &text,
                                     const struct ax25_address *path = nullptr)
{
    const struct ax25_address destination = { { "APRS" }, 0, false };
    const struct ax25_address source = { { "N0CALL" }, 7, false };
    uint8_t frame[512];
    size_t bits;
    REQUIRE(ax25_encode_ui(&destination, &source, path,
                           (path != nullptr) ? 1 : 0,
                           (const uint8_t *)text.data(), text.size(), frame,
                           sizeof(frame), &bits));

    uint8_t body[AX25_MAX_BODY + AX25_FCS_BYTES];
    const size_t length = ax25_unpack(frame, sizeof(frame), bits, body,
                                      sizeof(body));
    REQUIRE(length > 0);
    uint8_t packet[IL2P_PACKET_MAX];
    const int size = il2p_encode(body, length, packet, sizeof(packet));
    REQUIRE(size > 0);

    std::vector<uint8_t> out(PREAMBLE, 0xAA);
    out.insert(out.end(), packet, packet + size);
    out.push_back(0xAA);
    il2p_toNrzi(out.data(), out.size());
    return out;
}

static std::vector<int16_t> modulate(const std::vector<uint8_t> &data)
{
    std::vector<int16_t> samples(data.size() * 8 * SAMPLES_PER_BIT);
    struct ax25_modulator modulator;

    REQUIRE(ax25_modulator_init(&modulator, data.data(), data.size(),
                                data.size() * 8, 24000, 8000));
    REQUIRE(ax25_modulator_generate(&modulator, samples.data(), samples.size())
            == samples.size());
    return samples;
}

/*
 * Replace the samples of whole bytes by noise.
 */
static void spoil(std::vector<int16_t> &samples, const size_t byte,
                  const size_t count, std::mt19937 &random)
{
    std::uniform_int_distribution<int> noise(-8000, 8000);
    const size_t step = 8 * SAMPLES_PER_BIT;

    for (size_t i = byte * step; i < ((byte + count) * step); i++)
        samples[i] = (int16_t)noise(random);
}

static std::vector<struct received> receive(const std::vector<int16_t> &samples)
{
    std::vector<struct received> frames;
    auto decoder = std::make_unique<struct ax25_afsk_decoder>();
    REQUIRE(ax25_afsk_decoder_init(decoder.get(), 24000));

    for (size_t at = 0; at < samples.size(); at += 480) {
        struct received frame = {};
        uint8_t information[256];
        size_t length = 0;
        if (ax25_afsk_decoder_process(
                decoder.get(), &samples[at],
                std::min((size_t)480, samples.size() - at), &frame.destination,
                &frame.source, &frame.path, information, sizeof(information),
                &length)) {
            frame.text.assign((const char *)information, length);
            frames.push_back(frame);
        }
    }

    return frames;
}

TEST_CASE("FX.25 block received from a satellite", "[aprs][fx25]")
{
    uint8_t block[FX25_BLOCK_MAX];
    static_assert(sizeof(RECORDED) == sizeof(block), "One whole block");
    memcpy(block, RECORDED, sizeof(block));

    REQUIRE(fx25_blockLength(0) == sizeof(block));
    REQUIRE(fx25_decode(0, block) == 239);

    size_t wrong = 0;
    for (size_t i = 0; i < sizeof(block); i++)
        wrong += (block[i] != RECORDED[i]) ? 1 : 0;
    REQUIRE(wrong == 7);
    REQUIRE(block[127] != RECORDED[127]);
    REQUIRE(block[254] != RECORDED[254]);

    // The closing flag begins inside byte 164
    uint8_t body[AX25_MAX_BODY + AX25_FCS_BYTES];
    size_t length = 0;
    for (size_t bits = 160 * 8; (bits < (170 * 8)) && (length == 0); bits++)
        length = ax25_unpack(block, sizeof(block), bits, body, sizeof(body));

    struct received frame = {};
    uint8_t information[256];
    size_t informationLength = 0;
    REQUIRE(ax25_parse_ui(body, length, &frame.destination, &frame.source,
                          &frame.path, information, sizeof(information),
                          &informationLength));
    REQUIRE(std::string(frame.source.callsign) == "KD4HBO");
    REQUIRE(frame.source.ssid == 1);
    REQUIRE(std::string((const char *)information, informationLength)
            == "SYS 241830 65535 0 30 0 ffb8 0f18 ffd0 0bd0 fff1 1298 fe75 "
               "0fc0 ffea 10d8 fff0 1190 13.8 5.0 9.9  .13 0.13 1.79 11.06 "
               "8.19 8.19 41 45 42  ");
}

TEST_CASE("FX.25 tags with wrong bits", "[aprs][fx25]")
{
    REQUIRE(fx25_findTag(0xB74DB7DF8A532F3EULL) == 0);
    REQUIRE(fx25_findTag(0x4A4ABEC4A724B796ULL) == 10);
    REQUIRE(fx25_findTag(0x4A4ABEC4A724B796ULL ^ 0x8000000100030078ULL) == 10);
    REQUIRE(fx25_findTag(0x4A4ABEC4A724B796ULL ^ 0x80000001000300F9ULL) < 0);
    REQUIRE(fx25_findTag(0) < 0);
}

TEST_CASE("FX.25 is read with and without the correction", "[aprs][fx25]")
{
    std::mt19937 random(3);

    // From the shortest block to the longest
    for (size_t length : { 5, 40, 80, 150, 175, 190 }) {
        const std::string text(length, 'x');
        const auto data = makeFx25(text);
        auto samples = modulate(data);
        samples.insert(samples.begin(), 7, 0);

        auto frames = receive(samples);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0].text == text);

        // Seven bytes in the addresses and the text
        samples = modulate(data);
        const size_t block = PREAMBLE + FX25_TAG_BYTES;
        spoil(samples, block + 3, 3, random);
        spoil(samples, block + 18, 3, random);
        frames = receive(samples);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0].text == text);
        REQUIRE(std::string(frames[0].source.callsign) == "N0CALL");
    }
}

TEST_CASE("Every FX.25 format is received", "[aprs][fx25]")
{
    static constexpr uint64_t TAGS[] = {
        0xB74DB7DF8A532F3EULL, 0x26FF60A600CC8FDEULL, 0xC7DC0508F3D9B09EULL,
        0x8F056EB4369660EEULL, 0x6E260B1AC5835FAEULL, 0xFF94DC634F1CFF4EULL,
        0x1EB7B9CDBC09C00EULL, 0xDBF869BD2DBB1776ULL, 0x3ADB0C13DEAE2836ULL,
        0xAB69DB6A543188D6ULL, 0x4A4ABEC4A724B796ULL,
    };
    static constexpr size_t DATA[] = { 239, 128, 64,  32,  223, 128,
                                       64,  32,  191, 128, 64 };
    static constexpr size_t PARITY[] = { 16, 16, 16, 16, 32, 32,
                                         32, 32, 64, 64, 64 };
    std::mt19937 random(4);

    for (size_t format = 0; format < 11; format++) {
        size_t bits;
        const auto frame = makeFrame("hi", &bits);
        std::vector<uint8_t> data(PREAMBLE, 0x7E);
        for (size_t i = 0; i < 8; i++)
            data.push_back((uint8_t)(TAGS[format] >> (8 * i)));
        const size_t start = data.size();
        data.insert(data.end(), frame.begin(), frame.begin() + (bits + 7) / 8);
        data.resize(start + DATA[format], 0x7E);
        std::vector<uint8_t> parity(PARITY[format]);
        rs_encode(&data[start], DATA[format], parity.data(), parity.size(), 1,
                  RS_BLOCK_MAX - DATA[format] - PARITY[format]);
        data.insert(data.end(), parity.begin(), parity.end());
        data.push_back(0x7E);

        auto samples = modulate(data);
        spoil(samples, start + 6, 4, random);
        const auto frames = receive(samples);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0].text == "hi");
    }
}

/*
 * A short block with its parity as another decoder (Dire Wolf 1.8) wants it,
 * tried with generated audio on 2026-12-31. The frame is N0CALL>APRS.
 */
static const uint8_t SHORT_DATA[] = {
    0x7E, 0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0x60, 0x9C, 0x60, 0x86, 0x82,
    0x98, 0x98, 0x61, 0x03, 0xF0, 0x3E, 0xEC, 0xC2, 0xE4, 0xD2, 0xC2, 0xDC,
    0xE8, 0x40, 0xC2, 0xCC, 0xE8, 0xCA, 0xE4, 0xA0, 0xA5, 0xFC, 0xFC, 0xFC,
    0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC,
    0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC,
    0xFC, 0xFC, 0xFC, 0xFC,
};
static const uint8_t SHORT_PARITY[] = {
    0xA8, 0xC6, 0xFD, 0x9D, 0xF1, 0x8E, 0x8D, 0xD0, 0x1E, 0x69, 0x29, 0x06,
    0xF5, 0xE7, 0xFE, 0x1B,
};

TEST_CASE("FX.25 fills a short block before the parity", "[aprs][fx25]")
{
    uint8_t parity[sizeof(SHORT_PARITY)];

    rs_encode(SHORT_DATA, sizeof(SHORT_DATA), parity, sizeof(parity), 1,
              RS_BLOCK_MAX - sizeof(SHORT_DATA) - sizeof(parity));
    REQUIRE(memcmp(parity, SHORT_PARITY, sizeof(parity)) == 0);
}

TEST_CASE("A frame too long for FX.25 is refused", "[aprs][fx25]")
{
    size_t bits;
    const auto frame = makeFrame(std::string(250, 'x'), &bits);
    uint8_t block[FX25_ENCODED_MAX];
    REQUIRE(fx25_encode(frame.data(), bits, block, sizeof(block)) < 0);
}

TEST_CASE("IL2P example packets", "[aprs][il2p]")
{
    uint8_t packet[IL2P_PACKET_MAX];
    REQUIRE(il2p_encode(U_FRAME, sizeof(U_FRAME), packet, sizeof(packet))
            == (int)(IL2P_SYNC_BYTES + sizeof(U_PACKET)));
    REQUIRE(packet[0] == 0xF1);
    REQUIRE(packet[1] == 0x5E);
    REQUIRE(packet[2] == 0x48);
    REQUIRE(memcmp(&packet[3], U_PACKET, sizeof(U_PACKET)) == 0);

    memcpy(packet, U_PACKET, sizeof(U_PACKET));
    REQUIRE(il2p_packetLength(packet) == (int)sizeof(U_PACKET));
    packet[4] ^= 0x18;  // A byte of the header
    packet[16] ^= 0x02; // and a bit of the check
    uint8_t frame[IL2P_AX25_MAX];
    REQUIRE(il2p_decode(packet, sizeof(U_PACKET), frame, sizeof(frame))
            == (int)sizeof(U_FRAME));
    REQUIRE(memcmp(frame, U_FRAME, sizeof(U_FRAME)) == 0);

    // Payload of the I-frame example
    uint8_t block[] = { 0x3C, 0x69, 0x9F, 0x0C, 0x75, 0x5A, 0x38, 0xA1, 0x7F,
                        0xA5, 0xDA, 0xD8, 0xF6, 0xEA, 0x57, 0x37, 0x3D, 0xB1,
                        0x2A, 0xB0, 0xDE, 0x44, 0xA8, 0x20, 0xD0 };
    block[3] ^= 0xFF;
    REQUIRE(il2p_decodeBlock(block, 9, 16) == 1);
    REQUIRE(memcmp(block, "012345678", 9) == 0);
}

TEST_CASE("IL2P through modulator and decoder", "[aprs][il2p]")
{
    std::mt19937 random(5);

    for (size_t length : { 1, 40, 239, 240, 256 }) {
        const std::string text(length, 'y');
        auto samples = modulate(makeIl2p(text));
        samples.insert(samples.begin(), 13, 0);
        auto frames = receive(samples);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0].text == text);
        REQUIRE(frames[0].source.ssid == 7);
        REQUIRE(std::string(frames[0].destination.callsign) == "APRS");

        samples = modulate(makeIl2p(text));
        spoil(samples, PREAMBLE + IL2P_SYNC_BYTES + IL2P_HEADER_BYTES + 2, 6,
              random);
        frames = receive(samples);
        REQUIRE(frames.size() == 1);
        REQUIRE(frames[0].text == text);
    }

    const struct ax25_address digipeater = { { "WIDE1" }, 1, false };
    const auto frames = receive(modulate(makeIl2p("via", &digipeater)));
    REQUIRE(frames.size() == 1);
    REQUIRE(frames[0].path.length == 1);
    REQUIRE(std::string(frames[0].path.address[0].callsign) == "WIDE1");
}

TEST_CASE("Frames one after the other are all read, once", "[aprs][fx25]")
{
    std::vector<int16_t> samples;
    std::vector<std::string> sent;

    // Longer than the bit buffer several times, the same text twice
    for (int i = 0; i < 30; i++) {
        const std::string text = "frame " + std::to_string(i / 2);
        size_t bits;
        auto plain = makeFrame(text, &bits);
        plain.resize((bits + 7) / 8);
        plain.insert(plain.begin(), PREAMBLE, 0x7E);
        for (const auto &data : { plain, makeFx25(text), makeIl2p(text) }) {
            const auto part = modulate(data);
            samples.insert(samples.end(), part.begin(), part.end());
            sent.push_back(text);
        }
    }

    const auto frames = receive(samples);
    REQUIRE(frames.size() == sent.size());
    for (size_t i = 0; i < sent.size(); i++)
        REQUIRE(frames[i].text == sent[i]);
}

TEST_CASE("Noise holds no frames", "[aprs][fx25][il2p]")
{
    std::mt19937 random(6);
    std::uniform_int_distribution<int> noise(-8000, 8000);
    std::vector<int16_t> samples(24000 * 120);
    for (auto &sample : samples)
        sample = (int16_t)noise(random);

    REQUIRE(receive(samples).empty());
}

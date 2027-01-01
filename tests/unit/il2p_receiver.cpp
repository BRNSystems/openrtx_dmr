/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <random>
#include <vector>

#include "protocols/data/Il2pReceiver.hpp"
#include "protocols/data/ax25.h"
#include "protocols/data/pocsag_modulator.h"

static constexpr uint32_t TX_RATE = 48000;
static constexpr size_t PREAMBLE = 150;
static constexpr int16_t AMPLITUDE = 4000;

/*
 * An AX.25 frame of a text, without flags and FCS.
 */
static std::vector<uint8_t> makeFrame(const char *text)
{
    static const uint8_t header[] = {
        0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0xE0, // APRS
        0x9E, 0x9A, 0x62, 0x82, 0x84, 0x86, 0x61, // OM1ABC
        0x03, 0xF0,
    };
    std::vector<uint8_t> frame(header, header + sizeof(header));
    frame.insert(frame.end(), text, text + strlen(text));
    return frame;
}

/*
 * The baseband of a packet as the receiver samples it.
 */
static std::vector<int16_t> makeSignal(const std::vector<uint8_t> &frame,
                                       const bool inverted, const float noise,
                                       const int16_t offset,
                                       const size_t damaged = 0)
{
    std::vector<uint8_t> packet(PREAMBLE + IL2P_PACKET_MAX + 1, 0xAA);
    const int length = il2p_encode(frame.data(), frame.size(),
                                   &packet[PREAMBLE], IL2P_PACKET_MAX);
    REQUIRE(length > 0);
    for (size_t i = 0; i < damaged; i++)
        packet[PREAMBLE + IL2P_SYNC_BYTES + IL2P_HEADER_BYTES + (3 * i)] ^=
            0x5A;

    struct pocsag_modulator modulator;
    REQUIRE(pocsag_modulator_init(&modulator, packet.data(),
                                  PREAMBLE + length + 1, TX_RATE,
                                  Il2pReceiver::BAUD, AMPLITUDE, !inverted));
    pocsag_modulator_setSlope(&modulator, 6);

    std::mt19937 rng(1);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    std::vector<int16_t> signal;
    for (size_t i = 0; i < 3000; i++)
        signal.push_back((int16_t)(offset + (noise * normal(rng))));
    int16_t pair[2];
    while (pocsag_modulator_generate(&modulator, pair, 2) == 2)
        signal.push_back((int16_t)(offset + pair[1] + (noise * normal(rng))));
    for (size_t i = 0; i < 500; i++)
        signal.push_back((int16_t)(offset + (noise * normal(rng))));

    return signal;
}

static size_t receive(Il2pReceiver &receiver,
                      const std::vector<int16_t> &signal)
{
    size_t frames = 0;

    for (size_t i = 0; i < signal.size(); i += 480)
        frames += receiver.update(&signal[i],
                                  std::min<size_t>(480, signal.size() - i)) ?
                      1 :
                      0;

    return frames;
}

static bool isFrame(const Il2pReceiver &receiver,
                    const std::vector<uint8_t> &frame)
{
    return (receiver.length() == frame.size())
        && (memcmp(receiver.data(), frame.data(), frame.size()) == 0);
}

TEST_CASE("Packet at 4800 baud, sent and received", "[il2p]")
{
    const std::vector<uint8_t> frame = makeFrame(">Hello at 4800 baud");
    Il2pReceiver receiver;

    SECTION("either polarity, one after the other")
    {
        REQUIRE(receive(receiver, makeSignal(frame, false, 0, 0)) == 1);
        REQUIRE(isFrame(receiver, frame));
        const std::vector<uint8_t> other = makeFrame(">Another one");
        REQUIRE(receive(receiver, makeSignal(other, true, 0, 0)) == 1);
        REQUIRE(isFrame(receiver, other));
    }

    SECTION("with noise and off the centre")
    {
        REQUIRE(receive(receiver, makeSignal(frame, false, 1300, 2500)) == 1);
        REQUIRE(isFrame(receiver, frame));
    }

    SECTION("with bytes to correct")
    {
        REQUIRE(receive(receiver, makeSignal(frame, false, 0, 0, 6)) == 1);
        REQUIRE(isFrame(receiver, frame));
        REQUIRE(receive(receiver, makeSignal(frame, false, 0, 0, 9)) == 0);
    }

    SECTION("the longest frame")
    {
        const std::string text(AX25_MAX_INFORMATION, 'x');
        const std::vector<uint8_t> longest = makeFrame(text.c_str());
        REQUIRE(receive(receiver, makeSignal(longest, false, 300, 0)) == 1);
        REQUIRE(isFrame(receiver, longest));
    }
}

TEST_CASE("Packet at 4800 baud hears nothing in noise", "[il2p]")
{
    std::mt19937 rng(7);
    std::normal_distribution<float> normal(0.0f, 6000.0f);
    std::vector<int16_t> noise(300 * Il2pReceiver::SAMPLE_RATE);
    Il2pReceiver receiver;

    for (int16_t &sample : noise)
        sample = (int16_t)normal(rng);
    REQUIRE(receive(receiver, noise) == 0);
}

TEST_CASE("Packet at 4800 baud after minutes of noise", "[il2p]")
{
    const std::vector<uint8_t> frame = makeFrame(">Still here");
    std::mt19937 rng(9);
    std::normal_distribution<float> normal(0.0f, 6000.0f);
    std::vector<int16_t> noise(Il2pReceiver::SAMPLE_RATE);
    Il2pReceiver receiver;
    size_t heard = 0;

    for (size_t i = 0; i < 50; i++) {
        for (int16_t &sample : noise)
            sample = (int16_t)normal(rng);
        receive(receiver, noise);
        heard += receive(receiver, makeSignal(frame, false, 500, 0));
    }
    REQUIRE(heard == 50);
}

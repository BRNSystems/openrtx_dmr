/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "core/codec2_dmr.h"
#include "core/crc.h"

static constexpr size_t TONE_FRAMES = 25; // Half a second of speech
static constexpr double TONE_FREQ = 440.0;
static constexpr double TONE_AMPLITUDE = 8000.0;
static constexpr double SAMPLE_RATE = 8000.0;

using pcmFrame = std::array<int16_t, VOCODER_FRAME_SAMPLES>;
using voiceFrame = std::array<uint8_t, DMR_VOICE_FRAME_BYTES>;

/**
 * Fill a frame with the next samples of a sine tone.
 *
 * @param pcm: destination frame.
 * @param frame: index of the frame in the tone.
 */
static void toneFrame(pcmFrame &pcm, const size_t frame)
{
    const double step = 2.0 * M_PI * TONE_FREQ / SAMPLE_RATE;

    for (size_t i = 0; i < pcm.size(); i++) {
        size_t n = (frame * pcm.size()) + i;
        pcm[i] = static_cast<int16_t>(TONE_AMPLITUDE * std::sin(step * n));
    }
}

/**
 * @return true if any sample of the frame is not zero.
 */
static bool hasAudio(const pcmFrame &pcm)
{
    for (int16_t sample : pcm) {
        if (sample != 0)
            return true;
    }

    return false;
}

/**
 * Encode the tone, then decode the voice frame of its last frame, with the
 * decoder state warmed up by the previous ones.
 *
 * @param mangle: change made to the last voice frame before decoding it.
 * @return the last decoded frame.
 */
template <typename F>
static pcmFrame decodeTone(F mangle)
{
    const struct vocoder_ops *ops = &codec2Dmr_ops;
    voiceFrame frame;
    pcmFrame pcm;

    // As the codec thread does at the start of a call
    REQUIRE(ops->init() == 0);
    ops->reset();

    for (size_t i = 0; i < TONE_FRAMES; i++) {
        toneFrame(pcm, i);
        ops->encode(pcm.data(), frame.data());
        REQUIRE(frame[CODEC2_DMR_CRC_BYTE]
                == crc_itu8(frame.data(), CODEC2_DMR_CRC_BYTE));

        if (i == (TONE_FRAMES - 1))
            mangle(frame);

        ops->decode(frame.data(), pcm.data());
    }

    ops->terminate();
    return pcm;
}

TEST_CASE("CRC-8/I-432-1 check values", "[crc]")
{
    static const char CHECK[] = "123456789";
    static const uint8_t ZEROS[8] = { 0 };

    REQUIRE(crc_itu8(CHECK, strlen(CHECK)) == 0xA1);
    REQUIRE(crc_itu8(ZEROS, sizeof(ZEROS)) == 0x55);
}

TEST_CASE("DMR2 Codec2 frames decode to audio", "[dmr2][codec2]")
{
    pcmFrame pcm = decodeTone([](voiceFrame &) {});

    REQUIRE(hasAudio(pcm));
}

TEST_CASE("DMR2 frames failing the CRC are muted", "[dmr2][codec2]")
{
    SECTION("Bit error in the Codec2 bits")
    {
        pcmFrame pcm = decodeTone([](voiceFrame &f) { f[0] ^= 0x01; });
        REQUIRE(hasAudio(pcm) == false);
    }

    SECTION("All-zero frame, as from an idle slot")
    {
        pcmFrame pcm = decodeTone([](voiceFrame &f) { f.fill(0x00); });
        REQUIRE(hasAudio(pcm) == false);
    }
}

TEST_CASE("DMR2 vocoder reset keeps it usable", "[dmr2][codec2]")
{
    const struct vocoder_ops *ops = &codec2Dmr_ops;
    voiceFrame frame;
    pcmFrame pcm;

    REQUIRE(ops->init() == 0);
    ops->reset();

    toneFrame(pcm, 0);
    ops->encode(pcm.data(), frame.data());
    REQUIRE(frame[CODEC2_DMR_CRC_BYTE]
            == crc_itu8(frame.data(), CODEC2_DMR_CRC_BYTE));

    ops->terminate();
}

TEST_CASE("DMR2 vocoder without a state sends muted frames", "[dmr2][codec2]")
{
    const struct vocoder_ops *ops = &codec2Dmr_ops;
    voiceFrame frame;
    pcmFrame pcm;

    // No reset() after init(): no Codec2 state, as when it is out of memory
    REQUIRE(ops->init() == 0);

    toneFrame(pcm, 0);
    ops->encode(pcm.data(), frame.data());
    REQUIRE(frame[CODEC2_DMR_CRC_BYTE]
            != crc_itu8(frame.data(), CODEC2_DMR_CRC_BYTE));

    ops->decode(frame.data(), pcm.data());
    REQUIRE(hasAudio(pcm) == false);

    ops->terminate();
}

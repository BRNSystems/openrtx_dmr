/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "core/fir.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/YSF/Coding.hpp"
#include "protocols/YSF/Demodulator.hpp"
#include "protocols/YSF/FrameDecoder.hpp"
#include "protocols/YSF/FrameEncoder.hpp"
#include "FmCopy.hpp"

using namespace YSF;

static constexpr size_t SAMPLES_PER_SYMBOL = 5; // At 24 kHz
static constexpr float SYMBOL_GAIN = 2500.0f;
static constexpr size_t VOICE_FRAMES = 6;

/*
 * A DMR AMBE+2 frame with random vocoder bits.
 */
static ambe_t randomAmbe(std::mt19937 &rng)
{
    frame_t frame = {};
    ambe_t ambe;

    for (size_t i = 0; i < 13; i++)
        frame[PAYLOAD_OFFSET + 5 + i] = rng() & 0xFF;
    Coding::decodeVoice(frame, 0, ambe);
    return ambe;
}

/*
 * Discriminator samples of a transmission: root raised cosine shaped
 * symbols at 24 kHz, as the modulator makes them at 48 kHz, and noise.
 */
static std::vector<int16_t> baseband(const std::vector<frame_t> &frames,
                                     const float noise, std::mt19937 &rng)
{
    Fir<RRC_TAPS_24K.size()> rrc(RRC_TAPS_24K);
    std::normal_distribution<float> gauss(0.0f, noise);
    std::vector<int16_t> out;

    auto symbolOut = [&](int8_t symbol) {
        for (size_t i = 0; i < SAMPLES_PER_SYMBOL; i++) {
            float in = (i == 0) ? (symbol * SYMBOL_GAIN) : 0.0f;
            out.push_back(static_cast<int16_t>(rrc(in) + gauss(rng)));
        }
    };

    // Silence, then a preamble of alternating outer symbols
    for (size_t i = 0; i < 2000; i++)
        out.push_back(static_cast<int16_t>(gauss(rng)));
    for (size_t i = 0; i < 480; i++)
        symbolOut((i % 2) ? -3 : +3);

    for (const auto &frame : frames) {
        for (uint8_t byte : frame) {
            for (int8_t symbol : M17::byteToSymbols(byte))
                symbolOut(symbol);
        }
    }

    for (size_t i = 0; i < 2000; i++)
        out.push_back(static_cast<int16_t>(gauss(rng)));

    return out;
}

/*
 * Send a transmission through the demodulator and decoder.
 *
 * @param noise: standard deviation of the noise added.
 * @param exactVoice: check every voice bit, not only the protected fields.
 * @param at8k: through sample8k(), at 8 kHz as from the radio's own FM
 * demodulator.
 */
static void loopback(const float noise, const bool exactVoice,
                     const bool at8k = false)
{
    std::mt19937 rng(42);
    FrameEncoder encoder;
    std::vector<frame_t> frames(VOICE_FRAMES + 2);
    std::vector<std::array<ambe_t, BLOCKS>> voice(VOICE_FRAMES);

    encoder.reset("OM1ABC", "ALL", 0);
    encoder.encodeHeader(frames[0]);
    for (size_t i = 0; i < VOICE_FRAMES; i++) {
        for (auto &ambe : voice[i])
            ambe = randomAmbe(rng);
        encoder.encodeVoice(frames[i + 1], voice[i]);
    }
    encoder.encodeTerminator(frames.back());

    Demodulator demod;
    FrameDecoder decoder;
    demod.init();

    size_t received = 0;
    size_t voiceFrames = 0;
    std::vector<int16_t> signal = baseband(frames, noise, rng);
    if (at8k)
        signal = FmCopy::baseband8k(signal);

    for (int16_t sample : signal) {
        bool ready = at8k ? demod.sample8k(sample) : demod.sample(sample);
        if (ready == false)
            continue;

        const frame_t &frame = demod.frame();
        if (decoder.decode(frame) == false)
            continue;

        received++;
        if (decoder.fich().frameType() != FrameType::COMMUNICATIONS)
            continue;

        for (size_t i = 0; i < BLOCKS; i++) {
            ambe_t ambe;
            decoder.decodeVoice(frame, i, ambe);
            if (exactVoice)
                REQUIRE(ambe == voice[voiceFrames][i]);
        }
        voiceFrames++;
    }

    REQUIRE(received == frames.size());
    REQUIRE(voiceFrames == VOICE_FRAMES);
    REQUIRE(std::string(decoder.source().begin(), decoder.source().end())
            == "OM1ABC    ");
    demod.terminate();
}

TEST_CASE("YSF modem loopback", "[ysf]")
{
    SECTION("Clean signal")
    {
        loopback(1.0f, true);
    }

    // A few bit errors per frame: the FICH and callsigns are corrected, the
    // unprotected voice bits are not
    SECTION("With noise")
    {
        loopback(200.0f, false);
    }

    SECTION("At 8 kHz, band-limited to 2.75 kHz")
    {
        loopback(1.0f, true, true);
    }
}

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
#include <vector>

#include "ambe3600x2400_const.h"
#include "ambe3600x2450_const.h"
#include "core/ambe.h"
#include "mbeenc.h"

extern "C" {
#include "mbelib.h"
}

static constexpr size_t FRAMES = 50;
static constexpr size_t SETTLING = 10; // Frames of the filters of the encoder

using speech_t = std::vector<int16_t>;

/*
 * A voiced sound: harmonics of a pitch, falling with the frequency.
 */
static speech_t vowel(const float pitch, const float level)
{
    speech_t pcm(FRAMES * VOCODER_FRAME_SAMPLES);

    for (size_t n = 0; n < pcm.size(); n++) {
        float value = 0.0f;
        for (int k = 1; (k * pitch) < 3400.0f; k++)
            value += std::sin(2.0f * M_PI * k * pitch * n / 8000.0f) / k;
        pcm[n] = static_cast<int16_t>(value * level);
    }

    return pcm;
}

/*
 * Through the encoder and the decoder of a vocoder.
 */
static speech_t throughVocoder(const struct vocoder_ops &ops, speech_t pcm)
{
    std::vector<std::array<uint8_t, DMR_VOICE_FRAME_BYTES>> frames(FRAMES);
    speech_t out(pcm.size());

    REQUIRE(ops.init() == 0);
    ops.reset();
    for (size_t i = 0; i < FRAMES; i++)
        ops.encode(&pcm[i * VOCODER_FRAME_SAMPLES], frames[i].data());
    ops.reset();
    for (size_t i = 0; i < FRAMES; i++)
        ops.decode(frames[i].data(), &out[i * VOCODER_FRAME_SAMPLES]);
    ops.terminate();

    return out;
}

/*
 * Level of the part after the settling, RMS.
 */
static float levelOf(const speech_t &pcm)
{
    const size_t start = SETTLING * VOCODER_FRAME_SAMPLES;
    float sum = 0.0f;

    for (size_t n = start; n < pcm.size(); n++)
        sum += static_cast<float>(pcm[n]) * pcm[n];
    return std::sqrt(sum / (pcm.size() - start));
}

/*
 * How alike the sound is to itself one period of the pitch later, 0 to 1.
 */
static float periodicity(const speech_t &pcm, const float pitch)
{
    const size_t start = SETTLING * VOCODER_FRAME_SAMPLES;
    const size_t period = std::lround(8000.0f / pitch);
    float same = 0.0f;
    float energy = 1.0f;

    for (size_t n = start + period; n < pcm.size(); n++) {
        same += static_cast<float>(pcm[n]) * pcm[n - period];
        energy += static_cast<float>(pcm[n]) * pcm[n];
    }
    return same / energy;
}

static void checkVoice(const struct vocoder_ops &ops)
{
    for (const float pitch : { 100.0f, 160.0f, 250.0f }) {
        const speech_t in = vowel(pitch, 300.0f);
        const speech_t out = throughVocoder(ops, in);
        const float gain = levelOf(out) / levelOf(in);

        CAPTURE(pitch, gain, periodicity(out, pitch));
        // 24 dB is what the encoder and the decoder make of it together
        CHECK(gain > 8.0f);
        CHECK(gain < 32.0f);
        CHECK(periodicity(out, pitch) > 0.7f);
    }
}

TEST_CASE("Voice through the AMBE+2 vocoder of DMR", "[ambe]")
{
    checkVoice(ambe_ops);
}

TEST_CASE("The decoder finds no wrong bit in frames of the encoder", "[ambe]")
{
    speech_t pcm = vowel(130.0f, 1000.0f);

    // The tables of the vocoder, which the encoder needs as well
    REQUIRE(mbe_initResources() == 0);
    MBEEncoder encoder;

    for (size_t i = 0; i < FRAMES; i++) {
        std::array<uint8_t, DMR_VOICE_FRAME_BYTES> frame;
        char planes[4][24] = {};
        char voice[49];

        encoder.encode_dmr_frame(&pcm[i * VOCODER_FRAME_SAMPLES], frame.data());
        for (size_t n = 0; n < 72; n++) {
            // Interleaved over 4 columns, TS 102 361-1 B.3
            const size_t air = ((n * 4) % 72) + (n / 18);
            const char bit = (frame[air / 8] >> (7 - (air % 8))) & 1;
            if (n < 24)
                planes[0][23 - n] = bit;
            else if (n < 47)
                planes[1][46 - n] = bit;
            else if (n < 58)
                planes[2][57 - n] = bit;
            else
                planes[3][71 - n] = bit;
        }

        CHECK(mbe_eccAmbe3600x2450C0(planes) == 0);
        mbe_demodulateAmbe3600x2450Data(planes);
        CHECK(mbe_eccAmbe3600x2450Data(planes, voice) == 0);
    }
    mbe_freeResources();
}

TEST_CASE("Voice through the AMBE vocoder of D-STAR", "[ambe][dstar]")
{
    checkVoice(ambeDstar_ops);
}

TEST_CASE("The silence frame of D-STAR is silent", "[ambe][dstar]")
{
    // STD7.0 of JARL, chapter 6
    static constexpr std::array<uint8_t, DMR_VOICE_FRAME_BYTES> SILENCE = {
        0x9E, 0x8D, 0x32, 0x88, 0x26, 0x1A, 0x3F, 0x61, 0xE8,
    };
    speech_t pcm(FRAMES * VOCODER_FRAME_SAMPLES);

    REQUIRE(ambeDstar_ops.init() == 0);
    ambeDstar_ops.reset();
    for (size_t i = 0; i < FRAMES; i++)
        ambeDstar_ops.decode(SILENCE.data(), &pcm[i * VOCODER_FRAME_SAMPLES]);
    ambeDstar_ops.terminate();

    CAPTURE(levelOf(pcm));
    CHECK(levelOf(pcm) < 100.0f);
}

/*
 * FNV-1a over the bits of the numbers of a table, whose entries are numbers
 * or number the values.
 */
template <size_t ROWS, size_t COLUMNS>
static uint32_t tableHash(const uint8_t (&table)[ROWS][COLUMNS],
                          const float *values)
{
    uint32_t hash = 2166136261U;

    for (size_t i = 0; i < (ROWS * COLUMNS); i++) {
        const uint8_t entry = table[i / COLUMNS][i % COLUMNS];
        const float number = (values != nullptr) ? values[entry] : entry;
        uint32_t bits;
        memcpy(&bits, &number, sizeof(bits));
        for (int shift = 0; shift < 32; shift += 8)
            hash = (hash ^ ((bits >> shift) & 0xFF)) * 16777619U;
    }

    return hash;
}

TEST_CASE("The packed tables hold the numbers of the plain ones", "[ambe]")
{
    // The hashes are of the float and int tables of mbelib-neo
    CHECK(tableHash(AmbePlusPRBA24, AmbePlusValues24) == 0x1BB226E0);
    CHECK(tableHash(AmbePlusPRBA58, AmbePlusValues) == 0x77B973FB);
    CHECK(tableHash(AmbePlusHOCb5, AmbePlusValues) == 0x52BDFAAE);
    CHECK(tableHash(AmbePlusHOCb6, AmbePlusValues) == 0x2FE3EE9E);
    CHECK(tableHash(AmbePlusHOCb7, AmbePlusValues) == 0x12E0EB5D);
    CHECK(tableHash(AmbePlusHOCb8, AmbePlusValues) == 0xD401C3FC);
    CHECK(tableHash(AmbePlusVuv, nullptr) == 0x9CD73CC5);
    CHECK(tableHash(AmbeVuv, nullptr) == 0xA096F718);
    CHECK(tableHash(AmbeLmprbl, nullptr) == 0x0B21C905);
    using plusRow_t = const uint8_t[1][126];
    using row_t = const uint8_t[1][120];
    CHECK(tableHash(reinterpret_cast<plusRow_t &>(AmbePlusLtable), nullptr)
          == 0x729B9D01);
    CHECK(tableHash(reinterpret_cast<row_t &>(AmbeLtable), nullptr)
          == 0x51BCE7C1);
}

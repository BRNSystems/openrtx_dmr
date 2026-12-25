/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/ima_adpcm.h"

static constexpr size_t BLOCKS = 20;
static constexpr size_t SAMPLES = BLOCKS * IMA_ADPCM_BLOCK_SAMPLES;
static constexpr size_t FRAME = 160;

static std::vector<int16_t> tone(const double hz, const double amplitude)
{
    std::vector<int16_t> out(SAMPLES);
    for (size_t i = 0; i < SAMPLES; i++)
        out[i] = (int16_t)lround(amplitude
                                 * sin(2.0 * M_PI * hz * (double)i / 8000.0));
    return out;
}

// Encode in chunks of a given size, collecting the full blocks
static std::vector<uint8_t> encode(const std::vector<int16_t> &in,
                                   const size_t chunk)
{
    struct imaAdpcm s;
    std::vector<uint8_t> blocks;

    imaAdpcm_encodeReset(&s);
    for (size_t pos = 0; pos < in.size();) {
        const size_t n = std::min(chunk, in.size() - pos);
        size_t done = 0;
        while (done < n) {
            done += imaAdpcm_encode(&s, in.data() + pos + done, n - done);
            if (imaAdpcm_blockEnd(&s))
                blocks.insert(blocks.end(), s.block,
                              s.block + IMA_ADPCM_BLOCK_BYTES);
        }
        pos += n;
    }
    return blocks;
}

// Decode blocks into frames of FRAME samples, as playback does
static std::vector<int16_t> decode(const std::vector<uint8_t> &blocks)
{
    struct imaAdpcm s;
    std::vector<int16_t> out;
    size_t next = 0;
    int16_t frame[FRAME];
    bool more = true;

    imaAdpcm_decodeReset(&s);
    while (more) {
        size_t n = 0;
        while (n < FRAME) {
            if (imaAdpcm_blockEnd(&s)) {
                if (next >= blocks.size()) {
                    more = false;
                    break;
                }
                imaAdpcm_load(&s, blocks.data() + next);
                next += IMA_ADPCM_BLOCK_BYTES;
            }
            n += imaAdpcm_decode(&s, frame + n, FRAME - n);
        }
        out.insert(out.end(), frame, frame + n);
    }
    return out;
}

static double snrDb(const std::vector<int16_t> &ref,
                    const std::vector<int16_t> &got, const size_t skip)
{
    double sig = 0;
    double err = 0;
    for (size_t i = skip; i < ref.size(); i++) {
        const double d = (double)ref[i] - (double)got[i];
        sig += (double)ref[i] * ref[i];
        err += d * d;
    }
    return 10.0 * log10(sig / err);
}

TEST_CASE("IMA ADPCM finish preserves partial blocks", "[adpcm]")
{
    const size_t count = GENERATE(0, 1, 2, 80, 160, 161);
    int16_t input[IMA_ADPCM_BLOCK_SAMPLES];
    int16_t before[IMA_ADPCM_BLOCK_SAMPLES];
    int16_t after[IMA_ADPCM_BLOCK_SAMPLES];
    struct imaAdpcm enc;
    struct imaAdpcm dec;

    for (size_t i = 0; i < IMA_ADPCM_BLOCK_SAMPLES; i++)
        input[i] = (int16_t)(i * 193 - 15000);
    imaAdpcm_encodeReset(&enc);
    REQUIRE(imaAdpcm_encode(&enc, input, count) == count);
    imaAdpcm_decodeReset(&dec);
    imaAdpcm_load(&dec, enc.block);
    REQUIRE(imaAdpcm_decode(&dec, before, count) == count);

    const size_t finished = imaAdpcm_finish(&enc);
    REQUIRE(finished == ((count == IMA_ADPCM_BLOCK_SAMPLES) ? 0 : count));
    REQUIRE(imaAdpcm_finish(&enc) == 0);
    if (count != 0) {
        imaAdpcm_load(&dec, enc.block);
        REQUIRE(imaAdpcm_decode(&dec, after, count) == count);
        REQUIRE(memcmp(before, after, count * sizeof(*after)) == 0);
    }
}

TEST_CASE("IMA ADPCM silence encodes to zero codes", "[adpcm]")
{
    const std::vector<int16_t> in(SAMPLES, 0);
    const std::vector<uint8_t> blocks = encode(in, FRAME);

    REQUIRE(blocks.size() == BLOCKS * IMA_ADPCM_BLOCK_BYTES);
    for (const uint8_t b : blocks)
        REQUIRE(b == 0);
}

TEST_CASE("IMA ADPCM block layout", "[adpcm]")
{
    std::vector<int16_t> in(IMA_ADPCM_BLOCK_SAMPLES, 0);
    in[0] = -2;
    in[1] = 1000;
    const std::vector<uint8_t> blocks = encode(in, in.size());

    REQUIRE(blocks.size() == IMA_ADPCM_BLOCK_BYTES);
    // Header: the first sample little-endian, index 0, a zero byte
    REQUIRE(blocks[0] == 0xFE);
    REQUIRE(blocks[1] == 0xFF);
    REQUIRE(blocks[2] == 0);
    REQUIRE(blocks[3] == 0);
    // Sample 1 is far above the prediction with step 7: code 7, low nibble
    REQUIRE((blocks[4] & 0x0F) == 0x07);
    // The step index carries into the next block's header
    struct imaAdpcm s;
    imaAdpcm_encodeReset(&s);
    std::vector<int16_t> two(2 * IMA_ADPCM_BLOCK_SAMPLES, 0);
    two[1] = 30000;
    imaAdpcm_encode(&s, two.data(), IMA_ADPCM_BLOCK_SAMPLES);
    const uint8_t index = s.index;
    imaAdpcm_encode(&s, two.data() + IMA_ADPCM_BLOCK_SAMPLES, 1);
    REQUIRE(s.block[2] == index);
}

TEST_CASE("IMA ADPCM round trip of tones", "[adpcm]")
{
    // 4-bit differential coding loses about 6 dB an octave
    const double hz[] = { 300.0, 1000.0, 2500.0 };
    const double minSnr[] = { 30.0, 18.0, 14.0 };

    for (size_t t = 0; t < 3; t++) {
        const std::vector<int16_t> in = tone(hz[t], 12000.0);
        const std::vector<int16_t> out = decode(encode(in, FRAME));

        REQUIRE(out.size() == in.size());
        // The header samples are exact
        for (size_t b = 0; b < BLOCKS; b++)
            REQUIRE(out[b * IMA_ADPCM_BLOCK_SAMPLES]
                    == in[b * IMA_ADPCM_BLOCK_SAMPLES]);
        // Once the step has adapted
        CAPTURE(hz[t]);
        REQUIRE(snrDb(in, out, IMA_ADPCM_BLOCK_SAMPLES) > minSnr[t]);
    }
}

TEST_CASE("IMA ADPCM streams give the same blocks for any chunk", "[adpcm]")
{
    const std::vector<int16_t> in = tone(700.0, 8000.0);
    const std::vector<uint8_t> whole = encode(in, in.size());

    for (const size_t chunk : { (size_t)1, (size_t)7, FRAME, (size_t)320 })
        REQUIRE(encode(in, chunk) == whole);
}

TEST_CASE("IMA ADPCM full scale does not wrap", "[adpcm]")
{
    std::vector<int16_t> in(SAMPLES);
    for (size_t i = 0; i < SAMPLES; i++)
        in[i] = ((i / 40) & 1) ? INT16_MAX : INT16_MIN;
    const std::vector<int16_t> out = decode(encode(in, FRAME));

    // A square wave at full scale: the decoder follows it to the rails
    for (size_t i = IMA_ADPCM_BLOCK_SAMPLES; i < SAMPLES; i++) {
        if ((i % 40) == 39)
            REQUIRE(((in[i] > 0) ? (out[i] > 16000) : (out[i] < -16000)));
    }
}

TEST_CASE("IMA ADPCM damaged step index", "[adpcm]")
{
    uint8_t block[IMA_ADPCM_BLOCK_BYTES];
    memset(block, 0x77, sizeof(block));
    block[2] = 200;

    struct imaAdpcm s;
    int16_t out[IMA_ADPCM_BLOCK_SAMPLES];
    imaAdpcm_decodeReset(&s);
    REQUIRE(imaAdpcm_blockEnd(&s));
    REQUIRE(imaAdpcm_decode(&s, out, 1) == 0);
    imaAdpcm_load(&s, block);
    REQUIRE(s.index == IMA_ADPCM_INDEX_MAX);
    REQUIRE(imaAdpcm_decode(&s, out, IMA_ADPCM_BLOCK_SAMPLES)
            == IMA_ADPCM_BLOCK_SAMPLES);
    REQUIRE(imaAdpcm_blockEnd(&s));
}

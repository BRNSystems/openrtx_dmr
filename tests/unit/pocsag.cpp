/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "protocols/data/pocsag.h"
#include "protocols/data/pocsag_modulator.h"

static constexpr uint32_t ADC_RATE = 24000U;
static constexpr int32_t ADC_MIDDLE = 2048;

/*
 * Turn modulator samples into what the MD-UV380 ADC gives: a one-pole
 * high-pass (the radio's audio coupling), scaled to 12 bits around an
 * offset, with deterministic noise.
 */
static void toAdc(std::vector<int16_t> &samples, const size_t count,
                  const int32_t offset, const int32_t noise)
{
    uint32_t seed = 12345U;
    int32_t low = 0;

    for (size_t i = 0; i < count; i++) {
        const int32_t x = samples[i];
        // 1/512 at 24 kHz: corner near 7.5 Hz
        low += (x - low) / 512;
        seed = seed * 1103515245U + 12345U;
        const int32_t n = (int32_t)((seed >> 16) % (2U * noise + 1U)) - noise;
        samples[i] = (int16_t)(ADC_MIDDLE + offset + (x - low) / 16 + n);
    }
}

/*
 * Modulate a frame at the ADC rate into samples, preceded by some silence.
 */
static size_t modulate(const uint8_t *frame, const size_t size,
                       std::vector<int16_t> &samples, const size_t at)
{
    struct pocsag_modulator modulator;

    REQUIRE(pocsag_modulator_init(&modulator, frame, size, ADC_RATE, 1200U,
                                  12000, false));
    return pocsag_modulator_generate(&modulator, samples.data() + at,
                                     samples.size() - at);
}

/*
 * A POCSAG codeword for 21 information bits, written out from the code
 * definition: BCH(31,21) with x^10+x^9+x^8+x^6+x^5+x^3+1, even parity.
 */
static uint32_t codeword(const uint32_t information)
{
    uint32_t remainder = information << 10;

    for (int bit = 30; bit >= 10; bit--) {
        if (remainder & (1UL << bit))
            remainder ^= 0x769UL << (bit - 10);
    }

    const uint32_t word = (information << 11) | ((remainder & 0x3FFU) << 1);
    return word | (uint32_t)(__builtin_popcount(word) & 1);
}

static void putWord(uint8_t *out, const uint32_t word)
{
    out[0] = (uint8_t)(word >> 24);
    out[1] = (uint8_t)(word >> 16);
    out[2] = (uint8_t)(word >> 8);
    out[3] = (uint8_t)word;
}

TEST_CASE("POCSAG encodes and decodes an alphanumeric page", "[pocsag]")
{
    constexpr uint32_t capcode = 123456U;
    const char message[] = "OPENRTX TEST";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0;
    struct pocsag_address sender = {};
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U];

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    REQUIRE(frameSize == sizeof(frame));
    REQUIRE(pocsag_decode(frame, frameSize, capcode, &sender, decoded,
                          sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
    REQUIRE(std::strcmp(decoded, message) == 0);
}

TEST_CASE("POCSAG accepts either signal polarity", "[pocsag]")
{
    constexpr uint32_t capcode = 765432U;
    const char message[] = "INVERTED";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0;
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U];

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    for (size_t i = 0; i < frameSize; i++)
        frame[i] = static_cast<uint8_t>(~frame[i]);

    REQUIRE(pocsag_decode(frame, frameSize, capcode, nullptr, decoded,
                          sizeof(decoded)));
    REQUIRE(std::strcmp(decoded, message) == 0);
}

TEST_CASE("POCSAG rejects invalid input and undersized output", "[pocsag]")
{
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 99U;

    REQUIRE_FALSE(pocsag_encode(POCSAG_MAX_RIC + 1U, "TEST", frame,
                                sizeof(frame), &frameSize));
    REQUIRE(frameSize == 0U);
    REQUIRE_FALSE(
        pocsag_encode(1U, "TEST", frame, sizeof(frame) - 1U, &frameSize));
    REQUIRE_FALSE(pocsag_encode(1U, "", frame, sizeof(frame), &frameSize));
}

TEST_CASE("POCSAG NRZ samples preserve MSB-first bit timing", "[pocsag]")
{
    const uint8_t frame[] = { 0xA0U };
    struct pocsag_modulator modulator;
    int16_t samples[320];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 12000, false));
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));
    REQUIRE(samples[0] == -12000);
    REQUIRE(samples[39] == -12000);
    REQUIRE(samples[40] == 12000);
    REQUIRE(samples[79] == 12000);
    REQUIRE(samples[80] == -12000);
    REQUIRE(pocsag_modulator_generate(&modulator, samples, 1U) == 0U);
}

TEST_CASE("POCSAG pre-compensation boosts transitions and settles", "[pocsag]")
{
    // Inverted: one bit high, then a long run low: 1000 0000 0000 ...
    const uint8_t frame[] = { 0x80U, 0x00U, 0x00U, 0x00U };
    struct pocsag_modulator modulator;
    int16_t samples[32 * 40];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 8000, true));
    pocsag_modulator_set_compensation(&modulator, 256U, 1000U);
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));

    // The step at the first transition overshoots, then decays to the level
    REQUIRE(samples[40] < -12000);
    REQUIRE(samples[40] >= -3 * 8000);
    REQUIRE(samples[1279] < -7600);
    REQUIRE(samples[1279] > -8400);
    REQUIRE(samples[41] < samples[1279]);
}

TEST_CASE("POCSAG NRZ sample polarity can be inverted", "[pocsag]")
{
    const uint8_t frame[] = { 0x80U };
    struct pocsag_modulator modulator;
    int16_t samples[40];

    REQUIRE(pocsag_modulator_init(&modulator, frame, sizeof(frame), 48000U,
                                  1200U, 10000, true));
    REQUIRE(pocsag_modulator_generate(&modulator, samples,
                                      sizeof(samples) / sizeof(samples[0]))
            == sizeof(samples) / sizeof(samples[0]));
    REQUIRE(samples[0] == 10000);
    REQUIRE(samples[39] == 10000);
}

TEST_CASE("POCSAG discriminator decodes generated NRZ samples", "[pocsag]")
{
    constexpr uint32_t capcode = 123456U;
    const char message[] = "PAGE TEST";
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0U;
    struct pocsag_modulator modulator;
    struct pocsag_demodulator demodulator;
    // A bit of silence after the frame, as on the air, ends its last bit
    constexpr size_t tail = 40U;
    std::vector<int16_t> samples(POCSAG_MAX_FRAME_SIZE * 8U * 20U + tail);
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U] = {};
    struct pocsag_address sender = {};

    REQUIRE(pocsag_encode(capcode, message, frame, sizeof(frame), &frameSize));
    REQUIRE(pocsag_modulator_init(&modulator, frame, frameSize, 24000U, 1200U,
                                  12000, false));
    const size_t sampleCount =
        pocsag_modulator_generate(&modulator, samples.data(), samples.size());
    REQUIRE(sampleCount == frameSize * 8U * 20U);
    REQUIRE(pocsag_demodulator_init(&demodulator, 24000U, 1200U));
    REQUIRE(pocsag_demodulator_process(&demodulator, samples.data(),
                                       sampleCount + tail, &sender, decoded,
                                       sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
    REQUIRE(std::strcmp(decoded, message) == 0);

    REQUIRE(pocsag_modulator_init(&modulator, frame, frameSize, 24000U, 1200U,
                                  12000, true));
    const size_t invertedSampleCount =
        pocsag_modulator_generate(&modulator, samples.data(), samples.size());
    REQUIRE(invertedSampleCount == sampleCount);
    REQUIRE(pocsag_demodulator_init(&demodulator, 24000U, 1200U));
    decoded[0] = '\0';
    sender = {};
    REQUIRE(pocsag_demodulator_process(&demodulator, samples.data(),
                                       invertedSampleCount + tail, &sender,
                                       decoded, sizeof(decoded)));
    REQUIRE(sender.ric == capcode);
    REQUIRE(sender.function == 3U);
    REQUIRE(std::strcmp(decoded, message) == 0);
}
TEST_CASE("POCSAG decodes raw ADC samples with offset, noise and high-pass",
          "[pocsag]")
{
    constexpr uint32_t first = 1234567U;
    constexpr uint32_t second = 42U;
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    size_t frameSize = 0U;
    std::vector<int16_t> samples(3U * POCSAG_MAX_FRAME_SIZE * 8U * 20U);
    struct pocsag_demodulator demodulator;
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U] = {};
    struct pocsag_address sender = {};

    // Two pages back to back, then idle, through the ADC model
    REQUIRE(pocsag_encode(first, "FIRST PAGE 123", frame, sizeof(frame),
                          &frameSize));
    size_t count = 2000U;
    count += modulate(frame, frameSize, samples, count);
    REQUIRE(pocsag_encode(second, "SECOND", frame, sizeof(frame), &frameSize));
    count += 3000U;
    count += modulate(frame, frameSize, samples, count);
    count += 2000U;
    toAdc(samples, count, 300, 600);

    REQUIRE(pocsag_demodulator_init(&demodulator, ADC_RATE, 1200U));
    size_t done = 0U;
    std::vector<std::string> pages;
    std::vector<uint32_t> rics;
    // In blocks of 480, as OpMode_POCSAG reads them
    while (done < count) {
        const size_t n = std::min<size_t>(480U, count - done);
        if (pocsag_demodulator_process(&demodulator, samples.data() + done, n,
                                       &sender, decoded, sizeof(decoded))) {
            pages.emplace_back(decoded);
            rics.push_back(sender.ric);
        }
        done += n;
    }

    REQUIRE(pages.size() == 2U);
    REQUIRE(rics[0] == first);
    REQUIRE(pages[0] == "FIRST PAGE 123");
    REQUIRE(rics[1] == second);
    REQUIRE(pages[1] == "SECOND");
}

TEST_CASE("POCSAG decodes a numeric page", "[pocsag]")
{
    constexpr uint32_t ric = 8001U;
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    struct pocsag_address sender = {};
    char decoded[POCSAG_MAX_MESSAGE_LENGTH + 1U] = {};

    // Digits 1 2 3 4 5, then 6 and four spaces (0xC), each sent LSB first
    const uint8_t digits[10] = { 1, 2, 3, 4, 5, 6, 0xC, 0xC, 0xC, 0xC };
    uint32_t data[2] = { 0U, 0U };
    for (size_t i = 0; i < 10U; i++) {
        uint32_t reversed = 0U;
        for (unsigned b = 0; b < 4U; b++)
            reversed |= ((digits[i] >> b) & 1U) << (3U - b);
        data[i / 5U] |= reversed << (16U - 4U * (i % 5U));
    }

    memset(frame, 0xAA, POCSAG_PREAMBLE_BYTES);
    uint8_t *out = frame + POCSAG_PREAMBLE_BYTES;
    for (size_t batch = 0; batch < POCSAG_BATCH_COUNT; batch++) {
        putWord(out, POCSAG_SYNC_WORD);
        out += 4;
        for (size_t slot = 0; slot < POCSAG_BATCH_WORDS; slot++) {
            uint32_t word = POCSAG_IDLE_WORD;
            const size_t at = batch * POCSAG_BATCH_WORDS + slot;
            const size_t first = (ric & 7U) * 2U;
            if (at == first)
                word = codeword(((ric >> 3) << 2) | 0U);
            else if ((at == first + 1U) || (at == first + 2U))
                word = codeword((1UL << 20) | data[at - first - 1U]);
            putWord(out, word);
            out += 4;
        }
    }

    REQUIRE(pocsag_decode(frame, sizeof(frame), POCSAG_ANY_RIC, &sender,
                          decoded, sizeof(decoded)));
    REQUIRE(sender.ric == ric);
    REQUIRE(sender.function == 0U);
    REQUIRE(std::strcmp(decoded, "123456") == 0);
}

TEST_CASE("POCSAG decoder tells how good the page is", "[pocsag]")
{
    static constexpr uint32_t RIC = 1200U; // Frame 0: address in slot 0
    static constexpr size_t FIRST = POCSAG_PREAMBLE_BYTES + 4U;
    uint8_t frame[POCSAG_MAX_FRAME_SIZE];
    char text[POCSAG_MAX_MESSAGE_LENGTH + 1U];
    struct pocsag_address sender = {};
    size_t size = 0;

    REQUIRE(pocsag_encode(RIC, "Best of two", frame, sizeof(frame), &size));
    REQUIRE(pocsag_decode(frame, size, POCSAG_ANY_RIC, &sender, text,
                          sizeof(text)));
    REQUIRE(sender.wrong == 0U);
    REQUIRE_FALSE(sender.cut);

    frame[FIRST + 1U] ^= 0x10U; // Address
    frame[FIRST + 5U] ^= 0x11U; // First codeword of the text
    REQUIRE(pocsag_decode(frame, size, POCSAG_ANY_RIC, &sender, text,
                          sizeof(text)));
    REQUIRE(strcmp(text, "Best of two") == 0);
    REQUIRE(sender.wrong == 3U);
    REQUIRE_FALSE(sender.cut);

    frame[FIRST + 9U] ^= 0x15U; // Three in the second: not readable
    REQUIRE(pocsag_decode(frame, size, POCSAG_ANY_RIC, &sender, text,
                          sizeof(text)));
    REQUIRE(sender.cut);
    REQUIRE(strlen(text) < strlen("Best of two"));
}

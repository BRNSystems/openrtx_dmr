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

#include "protocols/data/FlexReceiver.hpp"
#include "protocols/data/bch31.h"
#include "protocols/data/flex.h"
#include "signal_file.hpp"

static constexpr size_t RATE = 24000;

/*
 * Word with its check bits, by the parity matrix of the last information bit.
 */
static uint32_t encode(const uint32_t info)
{
    uint32_t rest = 0;
    for (size_t i = 0; i < 21; i++) {
        const uint32_t top = ((rest >> 9) ^ (info >> i)) & 1U;
        rest = ((rest << 1) & 0x3FFU) ^ (top ? 0x369U : 0U);
    }

    uint32_t word = info;
    for (size_t i = 0; i < 10; i++)
        word |= ((rest >> (9 - i)) & 1U) << (21 + i);
    return word | ((__builtin_popcountl(word) & 1U) << 31);
}

static uint32_t corrected(uint32_t word)
{
    flex_correct(&word);
    return word;
}

/*
 * Fill in the check in the first four bits.
 */
static uint32_t summed(const uint32_t info)
{
    uint32_t word = info & ~0x0FU;
    while (!flex_sumRight(word))
        word++;
    return word;
}

static uint32_t vector(const uint32_t type, const uint32_t start,
                       const uint32_t count)
{
    return summed((type << 4) | (start << 7) | (count << 14));
}

/*
 * Text as words of three characters.
 */
static std::vector<uint32_t> characters(const std::string &text)
{
    std::vector<uint32_t> words;
    for (size_t i = 0; i < text.size(); i += 3) {
        uint32_t word = 0;
        for (size_t j = 0; j < 3; j++) {
            const uint32_t c = ((i + j) < text.size()) ? text[i + j] : 0x03;
            word |= c << (7 * j);
        }
        words.push_back(word);
    }
    return words;
}

struct Phase {
    std::vector<uint32_t> words = std::vector<uint32_t>(FLEX_WORDS, 0x1FFFFF);

    void put(const size_t at, const std::vector<uint32_t> &what)
    {
        for (size_t i = 0; i < what.size(); i++)
            words[at + i] = what[i];
    }

    std::vector<struct flexPage> pages() const
    {
        std::vector<struct flexPage> found;
        struct flexCursor cursor = { 0, 0 };
        struct flexPage page;
        while (flex_nextPage(words.data(), &cursor, &page))
            found.push_back(page);
        return found;
    }
};

struct Impairment {
    float gain = 1.0f;
    float noise = 0.0f;  ///< Standard deviation.
    float offset = 0.0f; ///< Of the mean, as from a wrong frequency.
    double clock = 1.0;  ///< Speed of the sender.
    size_t start = 0;    ///< Samples left out, to move the symbols.
    float cutoff = 0.0f; ///< Of a low pass, Hz.
};

/*
 * Low pass, a Hamming window of 31 samples.
 */
static std::vector<float> lowPass(const std::vector<float> &in,
                                  const float cutoff)
{
    static constexpr int HALF = 15;
    std::vector<float> taps;
    float sum = 0.0f;
    for (int i = -HALF; i <= HALF; i++) {
        const float x = 2.0f * cutoff / RATE;
        const float a = static_cast<float>(M_PI) * i;
        const float sinc = (i == 0) ? x : (std::sin(a * x) / a);
        taps.push_back(sinc * (0.54f + 0.46f * std::cos(a / HALF)));
        sum += taps.back();
    }

    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        for (size_t j = 0; (j < taps.size()) && (j <= i); j++)
            out[i] += in[i - j] * taps[j] / sum;
    }
    return out;
}

static std::vector<struct flexPage> receive(const std::vector<int16_t> &signal,
                                            const Impairment &how = {})
{
    static constexpr size_t BLOCK = 480;
    std::mt19937 rng(1600);
    std::normal_distribution<float> normal(0.0f, 1.0f);
    std::vector<struct flexPage> found;
    std::vector<float> samples;
    struct flexPage page;

    for (double at = how.start; at < (signal.size() - 1); at += how.clock) {
        const size_t i = static_cast<size_t>(at);
        const float part = at - i;
        const float value = signal[i] * (1.0f - part) + signal[i + 1] * part;
        samples.push_back(value * how.gain + how.offset
                          + how.noise * normal(rng));
    }
    if (how.cutoff > 0.0f)
        samples = lowPass(samples, how.cutoff);

    auto receiver = std::make_unique<FlexReceiver>();
    REQUIRE(sizeof(FlexReceiver) < 4096);
    std::vector<int16_t> block(BLOCK);
    for (size_t pos = 0; (pos + BLOCK) <= samples.size(); pos += BLOCK) {
        for (size_t i = 0; i < BLOCK; i++)
            block[i] = static_cast<int16_t>(samples[pos + i]);
        receiver->update(block.data(), BLOCK);
        while (receiver->nextPage(&page))
            found.push_back(page);
    }
    return found;
}

struct Signal {
    const char *file;
    uint32_t capcode;
    const char *text;
};

/// Files of scripts/gen_signals.py, one for each mode.
static const std::vector<Signal> SIGNALS = {
    { "flex_1600.wav", 1234567, "Clean room test" },
    { "flex_3200.wav", 123456789, "Second phase, long address" },
    { "flex_3200_4.wav", 1234567, "555-1234 U[2]" },
    { "flex_6400.wav", 1234567, "Four phases carry this one" },
};

static bool right(const Signal &signal, const Impairment &how)
{
    const auto pages = receive(readSignal(signal.file), how);
    return (pages.size() == 1) && (pages[0].capcode == signal.capcode)
        && (std::string(pages[0].text) == signal.text);
}

TEST_CASE("FLEX word corrects two wrong bits", "[flex]")
{
    // The last information bit alone sets the coefficients of the generator
    REQUIRE(encode(1U << 20) == 0xCB700000U);

    for (const uint32_t info : { 0U, 0x1FFFFFU, 0x12345U, 0x0ABCDEU }) {
        const uint32_t word = encode(info);
        REQUIRE(corrected(word) == info);
        for (size_t a = 0; a < 32; a++) {
            REQUIRE(corrected(word ^ (1UL << a)) == info);
            for (size_t b = a + 1; b < 32; b++) {
                const uint32_t two = word ^ (1UL << a) ^ (1UL << b);
                REQUIRE(corrected(two) == info);
                for (size_t c = b + 1; c < 32; c++)
                    REQUIRE(corrected(two ^ (1UL << c)) == FLEX_WORD_BAD);
            }
        }
    }
}

TEST_CASE("BCH (31, 21) counts the wrong bits", "[flex][pocsag]")
{
    uint32_t word = 0x7A89C197; // Idle word of POCSAG
    REQUIRE(bch31_correct(&word) == 0);
    word ^= 0x80000001;
    REQUIRE(bch31_correct(&word) == 2);
    REQUIRE(word == 0x7A89C197);
    word ^= 0x00100000;
    REQUIRE(bch31_correct(&word) == 1);
    word ^= 0x00700000;
    const uint32_t bad = word;
    REQUIRE(bch31_correct(&word) == -EBADMSG);
    REQUIRE(word == bad);
}

TEST_CASE("FLEX pages of a phase", "[flex]")
{
    Phase phase;
    REQUIRE(phase.pages().empty());

    // Four pages: text, digits, a tone and digits in the vector
    phase.put(0, { summed((1U + 4U) << 10) });
    phase.put(1,
              { 32768U + 1U, 32768U + 1933312U, 32768U + 77U, 32768U + 88U });
    phase.put(5,
              { vector(FLEX_ALPHANUMERIC, 10, 3), vector(FLEX_NUMERIC, 13, 0),
                vector(FLEX_SHORT, 1, 0), vector(FLEX_SHORT, 0x5C, 0x21) });
    phase.put(10, { 3U << 11 });
    phase.put(11, characters("sHello"));
    phase.put(13, { (1U << 2) | (2U << 6) | (3U << 10) | (0xCU << 14) });

    const auto pages = phase.pages();
    REQUIRE(pages.size() == 4);
    REQUIRE(pages[0].capcode == 1);
    REQUIRE(pages[0].type == FLEX_ALPHANUMERIC);
    REQUIRE(std::string(pages[0].text) == "Hello");
    REQUIRE(pages[1].capcode == 1933312);
    REQUIRE(std::string(pages[1].text) == "123");
    REQUIRE(std::string(pages[2].text) == "(tone)");
    REQUIRE(pages[3].capcode == 88);
    REQUIRE(std::string(pages[3].text) == "734");

    // A vector that is wrong loses only its page
    phase.words[5] = FLEX_WORD_BAD;
    phase.words[6] ^= 1U;
    REQUIRE(phase.pages().size() == 2);
}

TEST_CASE("FLEX text that is long or in parts", "[flex]")
{
    std::string text;
    for (size_t i = 0; i < 150; i++)
        text += static_cast<char>('A' + (i % 26));

    Phase phase;
    const auto words = characters("s" + text);
    const uint32_t count = words.size() + 1U;
    phase.put(0, { summed(2U << 10) });
    phase.put(1, { 32768U + 5U });
    phase.put(2, { vector(FLEX_ALPHANUMERIC, 3, count) });
    phase.put(3, { 3U << 11 });
    phase.put(4, words);

    std::string whole;
    auto pages = phase.pages();
    REQUIRE(pages.size() == 3);
    for (size_t i = 0; i < pages.size(); i++) {
        std::string part = pages[i].text;
        REQUIRE(part.size() < FLEX_TEXT_SIZE);
        if (i > 0) {
            REQUIRE(part.substr(0, 3) == "...");
            part = part.substr(3);
        }
        if ((i + 1) < pages.size()) {
            REQUIRE(part.substr(part.size() - 3) == "...");
            part = part.substr(0, part.size() - 3);
        }
        whole += part;
    }
    REQUIRE(whole == text);

    // A later part has no signature; more is to come
    phase.put(2, { vector(FLEX_ALPHANUMERIC, 3, 3) });
    phase.put(3, { (1U << 10) | (1U << 11) });
    phase.put(4, characters("middle"));
    pages = phase.pages();
    REQUIRE(pages.size() == 1);
    REQUIRE(std::string(pages[0].text) == "...middle...");

    // A word that is lost
    phase.words[4] = FLEX_WORD_BAD;
    REQUIRE(std::string(phase.pages()[0].text) == "...???dle...");
}

TEST_CASE("FLEX long addresses", "[flex]")
{
    // The limits of the sets (page A-30, tables A-20 and A-24)
    struct Case {
        uint32_t first;
        uint32_t second;
        uint32_t capcode;
    };
    const std::vector<Case> cases = {
        { 0x000001, 0x1FFFFE, 2101249 },
        { 0x008000, 0x1F7FFF, 1075843072 },
        { 0x000001, 0x1E0001, 1075843073 },
        { 0x008000, 0x1F0000, 3223326720U },
        { 0x1F8001, 0x1E0001, 3223326721U },
        { 0x1FFFFE, 0x1E7F80, 4292874238U },
    };

    for (const auto &one : cases) {
        Phase phase;
        phase.put(0, { summed(3U << 10) });
        phase.put(1, { one.first, one.second });
        phase.put(3, { vector(FLEX_ALPHANUMERIC, 5, 2), 3U << 11 });
        phase.put(5, characters("sOK"));
        const auto pages = phase.pages();
        REQUIRE(pages.size() == 1);
        CHECK(pages[0].capcode == one.capcode);
        CHECK(std::string(pages[0].text) == "OK");
    }
}

TEST_CASE("FLEX words of noise do no harm", "[flex]")
{
    std::mt19937 rng(88);
    for (size_t turn = 0; turn < 20000; turn++) {
        Phase phase;
        for (auto &word : phase.words)
            word = ((rng() % 8) == 0) ? FLEX_WORD_BAD : (rng() & 0x1FFFFF);
        phase.words[0] = summed(phase.words[0] & 0x1FFFFF);
        for (const auto &page : phase.pages())
            REQUIRE(strnlen(page.text, FLEX_TEXT_SIZE) < FLEX_TEXT_SIZE);
    }
}

TEST_CASE("FLEX signals of the generator, all modes", "[flex]")
{
    for (const auto &signal : SIGNALS) {
        CAPTURE(signal.file);
        CHECK(right(signal, {}));

        Impairment how;
        how.gain = -0.3f;
        CHECK(right(signal, how));
        how.gain = 0.05f;
        how.offset = 500.0f;
        CHECK(right(signal, how));
        for (size_t start = 1; start < 15; start++) {
            how = {};
            how.start = start;
            CHECK(right(signal, how));
        }
        for (const double clock : { 0.9999, 1.0001 }) {
            how = {};
            how.clock = clock;
            CHECK(right(signal, how));
        }
        // 500 Hz off, with a deviation of 4800
        how = {};
        how.gain = 0.5f;
        how.offset = 0.5f * 32767.0f * 500.0f / 4800.0f;
        CHECK(right(signal, how));
    }
}

TEST_CASE("FLEX in the bandwidth of the radio and noise", "[flex]")
{
    for (const auto &signal : SIGNALS) {
        CAPTURE(signal.file);
        Impairment how;
        how.gain = 0.5f;
        how.cutoff = 3000.0f;
        CHECK(right(signal, how));
        how.noise = 1500.0f;
        CHECK(right(signal, how));
    }

    // Two levels stand more
    Impairment how;
    how.gain = 0.5f;
    how.cutoff = 3000.0f;
    how.noise = 6000.0f;
    CHECK(right(SIGNALS[0], how));
    CHECK(right(SIGNALS[1], how));
}

TEST_CASE("FLEX has no pages in noise", "[flex]")
{
    // Ten minutes
    std::mt19937 rng(929);
    std::normal_distribution<float> normal(0.0f, 5000.0f);
    std::vector<int16_t> noise(600 * RATE);
    for (auto &sample : noise)
        sample = static_cast<int16_t>(normal(rng));
    REQUIRE(receive(noise).empty());
}

TEST_CASE("FLEX receiver goes on after a lost frame", "[flex]")
{
    const auto signal = readSignal(SIGNALS[0].file);
    std::mt19937 rng(3);
    std::normal_distribution<float> normal(0.0f, 5000.0f);
    // Ends in the third block, then noise and the same frame again
    std::vector<int16_t> samples(signal.begin(), signal.begin() + 24000);
    for (size_t i = 0; i < 12000; i++)
        samples.push_back(static_cast<int16_t>(normal(rng)));
    samples.insert(samples.end(), signal.begin(), signal.end());
    REQUIRE(receive(samples).size() == 2);
}

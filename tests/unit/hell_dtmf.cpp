/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/goertzel.hpp"
#include "protocols/data/dtmf.h"
#include "protocols/data/hell.h"

static constexpr uint32_t SAMPLE_RATE = 8000;
static constexpr size_t CHAR_PIXELS = HELL_COLUMNS * HELL_COLUMN_PIXELS;
static constexpr std::array<uint16_t, 8> DTMF_HZ = { 697,  770,  852,  941,
                                                     1209, 1336, 1477, 1633 };

/**
 * Render a whole transmission.
 */
template <typename G, typename R>
static std::vector<int16_t> renderAll(G *gen, R render)
{
    std::vector<int16_t> out;
    std::array<int16_t, 256> block;
    size_t n;

    do {
        n = render(gen, block.data(), block.size());
        out.insert(out.end(), block.begin(), block.begin() + n);
    } while (n == block.size());

    return out;
}

/**
 * Largest magnitude in a window of samples.
 */
static int peak(const std::vector<int16_t> &s, size_t from, size_t len)
{
    int m = 0;
    for (size_t i = from; (i < from + len) && (i < s.size()); i++)
        m = std::max(m, std::abs(static_cast<int>(s[i])));
    return m;
}

TEST_CASE("Hellschreiber pixels follow the font", "[hell]")
{
    // L: the left column all lit, the bottom row all lit, bottom first
    static const char L[] = "L";
    for (size_t p = 0; p < HELL_COLUMN_PIXELS; p++)
        REQUIRE(hell_pixel(L, 1, p));
    for (size_t col = 1; col < 5; col++) {
        size_t base = col * HELL_COLUMN_PIXELS;
        REQUIRE(hell_pixel(L, 1, base));
        REQUIRE(hell_pixel(L, 1, base + 1));
        for (size_t p = 2; p < HELL_COLUMN_PIXELS; p++)
            REQUIRE(hell_pixel(L, 1, base + p) == false);
    }

    // Spacing columns, a space, past the end: dark
    for (size_t p = 5 * HELL_COLUMN_PIXELS; p < CHAR_PIXELS; p++)
        REQUIRE(hell_pixel(L, 1, p) == false);
    for (size_t p = 0; p < CHAR_PIXELS; p++) {
        REQUIRE(hell_pixel(" ", 1, p) == false);
        REQUIRE(hell_pixel(L, 1, CHAR_PIXELS + p) == false);
    }

    // Lower case as upper case, unknown characters as '?'
    for (size_t p = 0; p < CHAR_PIXELS; p++) {
        REQUIRE(hell_pixel("q", 1, p) == hell_pixel("Q", 1, p));
        REQUIRE(hell_pixel("~", 1, p) == hell_pixel("?", 1, p));
    }
}

TEST_CASE("Hellschreiber keys the tone at 245 pixels a second", "[hell]")
{
    static const char TEXT[] = "CQ DE OM1ABC";
    const size_t len = strlen(TEXT);
    struct hell_generator gen;

    hell_init(&gen, TEXT, len, SAMPLE_RATE);
    std::vector<int16_t> s = renderAll(&gen, hell_render);

    const size_t lead = SAMPLE_RATE * HELL_LEAD_MS / 1000;
    const size_t pixels = len * CHAR_PIXELS;
    REQUIRE(s.size() == lead + (pixels * SAMPLE_RATE + 244) / HELL_PIXEL_RATE);
    REQUIRE(peak(s, 0, lead) == 0);

    // The middle of each pixel carries the tone exactly when it is lit
    const double pixelSamples = double(SAMPLE_RATE) / HELL_PIXEL_RATE;
    size_t lit = 0;
    for (size_t p = 0; p < pixels; p++) {
        size_t mid = lead + size_t((p + 0.3) * pixelSamples);
        bool on = peak(s, mid, size_t(pixelSamples * 0.4)) > 3000;
        REQUIRE(on == hell_pixel(TEXT, len, p));
        lit += on ? 1 : 0;
    }
    REQUIRE(lit > 0);
}

TEST_CASE("DTMF digits map to the standard tones", "[dtmf]")
{
    uint16_t low, high;

    REQUIRE(dtmf_frequencies('1', &low, &high));
    REQUIRE((low == 697 && high == 1209));
    REQUIRE(dtmf_frequencies('#', &low, &high));
    REQUIRE((low == 941 && high == 1477));
    REQUIRE(dtmf_frequencies('d', &low, &high));
    REQUIRE((low == 941 && high == 1633));
    REQUIRE(dtmf_frequencies('x', &low, &high) == false);

    REQUIRE(dtmf_valid("0123456789*#ABCD", 16));
    REQUIRE(dtmf_valid("12x", 3) == false);
    REQUIRE(dtmf_valid("", 0) == false);

    struct dtmf_generator gen;
    REQUIRE(dtmf_init(&gen, "1 2", 3, SAMPLE_RATE) == false);
}

TEST_CASE("DTMF audio decodes to the digits sent", "[dtmf]")
{
    static const char DIGITS[] = "159D*0#";
    const size_t len = strlen(DIGITS);
    struct dtmf_generator gen;

    REQUIRE(dtmf_init(&gen, DIGITS, len, SAMPLE_RATE));
    std::vector<int16_t> s = renderAll(&gen, dtmf_render);

    const size_t lead = SAMPLE_RATE * DTMF_LEAD_MS / 1000;
    const size_t tone = SAMPLE_RATE * DTMF_TONE_MS / 1000;
    const size_t gap = SAMPLE_RATE * DTMF_GAP_MS / 1000;
    REQUIRE(s.size() == lead + len * (tone + gap));
    REQUIRE(peak(s, 0, lead) == 0);

    std::array<float, 8> coeffs;
    for (size_t i = 0; i < coeffs.size(); i++)
        coeffs[i] = 2.0f
                  * std::cos(2.0f * float(M_PI) * DTMF_HZ[i] / SAMPLE_RATE);

    for (size_t d = 0; d < len; d++) {
        size_t start = lead + d * (tone + gap);
        Goertzel<8> g(coeffs);
        g.samples(s.data() + start, tone);

        // Strongest of the low group and of the high group
        size_t lowBin = 0, highBin = 4;
        for (size_t i = 0; i < 4; i++) {
            if (g.power(i) > g.power(lowBin))
                lowBin = i;
            if (g.power(4 + i) > g.power(highBin))
                highBin = 4 + i;
        }

        uint16_t low, high;
        REQUIRE(dtmf_frequencies(DIGITS[d], &low, &high));
        REQUIRE(DTMF_HZ[lowBin] == low);
        REQUIRE(DTMF_HZ[highBin] == high);
        REQUIRE(peak(s, start + tone, gap) == 0);
    }
}

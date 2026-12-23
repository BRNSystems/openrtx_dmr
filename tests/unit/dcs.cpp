/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/cps.h"
#include "core/dcs.h"

static constexpr uint32_t GOLAY_POLY = 0xC75;

/*
 * Remainder of a 23-bit word, parity in bits 22:12 and data in 11:0, divided
 * by the Golay generator: zero for a valid codeword.
 */
static uint32_t syndrome(const uint32_t word)
{
    const uint32_t data = word & 0xFFF;
    uint32_t rem = (data << 11) ^ ((word >> 12) & 0x7FF);

    for (int bit = 22; bit >= 11; bit--) {
        if (rem & (1UL << bit))
            rem ^= GOLAY_POLY << (bit - 11);
    }

    return rem;
}

TEST_CASE("DCS word of code 023 matches the AT1846S datasheet", "[dcs]")
{
    REQUIRE(dcs_word(0023) == 0x763813);
}

TEST_CASE("DCS words are Golay codewords with the marker", "[dcs]")
{
    for (size_t i = 0; i < DCS_CODE_NUM; i++) {
        const uint32_t word = dcs_word(dcs_codes[i]);
        REQUIRE((word & 0x1FF) == dcs_codes[i]);
        REQUIRE(((word >> 9) & 0x7) == 0x4);
        REQUIRE(word < (1UL << 23));
        REQUIRE(syndrome(word) == 0);
    }
}

TEST_CASE("DCS code table is sorted and complete", "[dcs]")
{
    REQUIRE(dcs_codes[0] == 0023);
    REQUIRE(dcs_codes[DCS_CODE_NUM - 1] == 0754);
    for (size_t i = 1; i < DCS_CODE_NUM; i++)
        REQUIRE(dcs_codes[i] > dcs_codes[i - 1]);
}

TEST_CASE("Tone stepping walks CTCSS, DCS and inverted DCS", "[dcs]")
{
    uint8_t type = TONE_CTCSS;
    uint8_t index = CTCSS_FREQ_NUM - 1;

    SECTION("Forward from the last CTCSS tone")
    {
        dcs_stepTone(&type, &index, true);
        REQUIRE(type == TONE_DCS);
        REQUIRE(index == 0);
    }

    SECTION("Back from the first CTCSS tone wraps to the last inverted code")
    {
        index = 0;
        dcs_stepTone(&type, &index, false);
        REQUIRE(type == TONE_DCS_INV);
        REQUIRE(index == DCS_CODE_NUM - 1);
    }

    SECTION("Forward from the last inverted code wraps to CTCSS")
    {
        type = TONE_DCS_INV;
        index = DCS_CODE_NUM - 1;
        dcs_stepTone(&type, &index, true);
        REQUIRE(type == TONE_CTCSS);
        REQUIRE(index == 0);
    }

    SECTION("A full forward cycle returns to the start")
    {
        type = TONE_CTCSS;
        index = 0;
        for (size_t i = 0; i < CTCSS_FREQ_NUM + 2 * DCS_CODE_NUM; i++)
            dcs_stepTone(&type, &index, true);
        REQUIRE(type == TONE_CTCSS);
        REQUIRE(index == 0);
    }

    SECTION("An index out of range restarts")
    {
        type = TONE_CTCSS;
        index = CTCSS_FREQ_NUM;
        dcs_stepTone(&type, &index, true);
        REQUIRE(type == TONE_CTCSS);
        REQUIRE(index == 0);
    }
}

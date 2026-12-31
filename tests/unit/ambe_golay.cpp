/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "cgolay24128.h"

extern "C" {
#include "mbelib.h"
}

/*
 * Remainder of the data divided by the generator x^11 + x^10 + x^6 + x^5 +
 * x^4 + x^2 + 1 of the Golay code, behind the data.
 */
static unsigned int divided(const unsigned int data)
{
    unsigned int rest = data << 11;

    for (int bit = 22; bit >= 11; bit--) {
        if (((rest >> bit) & 1U) != 0U)
            rest ^= 0xC75U << (bit - 11);
    }

    return (data << 11) | rest;
}

TEST_CASE("Every Golay code word of the DMR voice encoder", "[ambe][golay]")
{
    for (unsigned int data = 0; data < 4096; data++) {
        const unsigned int word = divided(data);
        REQUIRE(CGolay24128::encode23127(data) == (word << 1));
        REQUIRE(CGolay24128::encode24128(data)
                == ((word << 1) | (__builtin_popcount(word) & 1)));
    }
}

/*
 * The code is linear and perfect: the 2048 patterns of up to three wrong bits
 * give each syndrome once, whatever the data is.
 */
TEST_CASE("The voice decoder repairs every pattern of three wrong bits",
          "[ambe][golay]")
{
    static const unsigned int words[] = { 0x000, 0xFFF, 0xA53 };
    unsigned int patterns = 0;

    for (unsigned int errors = 0; errors < (1U << 23); errors++) {
        if (__builtin_popcount(errors) > 3)
            continue;

        patterns++;
        for (const unsigned int data : words) {
            long block = (long)(divided(data) ^ errors);
            mbe_checkGolayBlock(&block);
            REQUIRE(block == (long)data);
        }
    }

    REQUIRE(patterns == 2048);
}

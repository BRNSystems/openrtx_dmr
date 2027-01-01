/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "protocols/data/dmr_colorcode.h"

/// Noise between the bursts of a radio in simplex, never twice the same.
static uint8_t noise(const uint32_t slot)
{
    return (5 + (slot * 7)) % 16;
}

TEST_CASE("DMR colour code is found with noise in every other slot", "[dmr]")
{
    struct dmrColorCodes codes;
    dmrColorCode_reset(&codes);

    int wrong = 0;
    uint32_t foundAt = 0;
    for (uint32_t slot = 0; slot < 40; slot++) {
        const bool burst = (slot % 2) == 0;
        const uint8_t cc = burst ? 1 : noise(slot);
        if (dmrColorCode_heard(&codes, cc)) {
            if (cc != 1)
                wrong++;
            else if (foundAt == 0)
                foundAt = slot;
        }
    }

    REQUIRE(wrong == 0);
    REQUIRE(foundAt == 6); // The fourth burst
}

TEST_CASE("DMR colour code is not found in noise", "[dmr]")
{
    struct dmrColorCodes codes;
    dmrColorCode_reset(&codes);

    uint32_t state = 1;
    int found = 0;
    for (int i = 0; i < 10000; i++) {
        state = (state * 1103515245U) + 12345U;
        if (dmrColorCode_heard(&codes, (state >> 16) & 0x0F))
            found++;
    }

    // 0.9 % by chance; twice in a row would be 6 %
    REQUIRE(found < 150);

    // Nothing is known after a reset, not even colour code 0
    dmrColorCode_reset(&codes);
    REQUIRE(dmrColorCode_heard(&codes, 0) == false);
}

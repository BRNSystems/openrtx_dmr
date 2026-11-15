/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: Apache-2.0 AND GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/ook.h"

TEST_CASE("EV1527 encoding preserves bit and sync timings", "[ook]")
{
    struct ook_pulse pulses[50];
    size_t count = 0U;

    REQUIRE(ook_encode(OOK_PROTOCOL_EV1527, 0xABCDEU, 5U, 0U, 350U, 1U,
                       pulses, 50U, &count));
    REQUIRE(count == 50U);
    REQUIRE(pulses[0].carrier_on);
    REQUIRE(pulses[0].duration_us == 1050U);
    REQUIRE_FALSE(pulses[1].carrier_on);
    REQUIRE(pulses[1].duration_us == 350U);
    REQUIRE(pulses[2].carrier_on);
    REQUIRE(pulses[2].duration_us == 350U);
    REQUIRE(pulses[3].duration_us == 1050U);
    REQUIRE(pulses[48].duration_us == 350U);
    REQUIRE(pulses[49].duration_us == 10850U);
}

TEST_CASE("PT2262 emits each trit as its two encoded symbols", "[ook]")
{
    struct ook_pulse pulses[14];
    size_t count = 0U;

    REQUIRE(ook_encode(OOK_PROTOCOL_PT2262, 0b000110U, 3U, 0U, 350U, 1U,
                       pulses, 14U, &count));
    REQUIRE(count == 14U);
    REQUIRE(pulses[0].carrier_on);
    REQUIRE(pulses[0].duration_us == 350U);
    REQUIRE(pulses[1].duration_us == 1050U);
    REQUIRE(pulses[4].duration_us == 1050U);
    REQUIRE(pulses[6].duration_us == 1050U);
    REQUIRE(pulses[8].duration_us == 350U);
    REQUIRE(pulses[10].duration_us == 1050U);
    REQUIRE(pulses[13].duration_us == 10850U);
}

TEST_CASE("Inverted rc-switch protocol inverts carrier levels", "[ook]")
{
    struct ook_pulse pulses[8];
    size_t count = 0U;

    REQUIRE(ook_encode(OOK_PROTOCOL_RCSWITCH, 5U, 3U, 6U, 450U, 1U,
                       pulses, 8U, &count));
    REQUIRE(count == 8U);
    REQUIRE_FALSE(pulses[0].carrier_on);
    REQUIRE(pulses[0].duration_us == 900U);
    REQUIRE(pulses[1].carrier_on);
    REQUIRE(pulses[1].duration_us == 450U);
    REQUIRE_FALSE(pulses[6].carrier_on);
    REQUIRE(pulses[6].duration_us == 10350U);
}

TEST_CASE("OOK validation fails without writing a partial sequence", "[ook]")
{
    struct ook_pulse pulses[49];
    size_t count = 99U;

    REQUIRE_FALSE(ook_encode(OOK_PROTOCOL_EV1527, 0xABCDEU, 5U, 0U, 350U,
                             1U, pulses, 49U, &count));
    REQUIRE(count == 0U);
    REQUIRE_FALSE(ook_encode(OOK_PROTOCOL_PT2262, 3U, 1U, 0U, 350U, 1U,
                             pulses, 49U, &count));
}
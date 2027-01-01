/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/rx_all.h"
#include "rtx/rtx.h"

/*
 * The radio, stepped every 10 ms.
 */
struct radio {
    struct rxAll all = {};
    struct rxAllInput in = {};
    uint32_t now = UINT32_MAX - 5000; ///< Wraps during the tests.
    uint8_t mode = OPMODE_NONE;

    explicit radio(const uint8_t home)
    {
        in.found = OPMODE_NONE;
        in.hold = RX_ALL_HOLD_3S;
        in.fm = RX_ALL_FM_1S;
        rxAll_start(&all, home, now);
        run(1000);
    }

    void run(const uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += 10) {
            now += 10;
            mode = rxAll_update(&all, &in, now);
        }
    }

    void find(const uint8_t what)
    {
        in.found = what;
        run(10);
        in.found = OPMODE_NONE;
    }
};

TEST_CASE("A digital call is received in its mode", "[rxall]")
{
    radio r(OPMODE_FM);
    REQUIRE(r.mode == OPMODE_DETECT);

    r.in.carrier = true;
    r.run(100);
    r.find(OPMODE_YSF);
    REQUIRE(r.mode == OPMODE_YSF);
    r.run(500);
    r.in.heard = true;
    r.run(20000);
    REQUIRE(r.mode == OPMODE_YSF);

    // Kept for the answer
    r.in.heard = false;
    r.in.carrier = false;
    r.run(2900);
    REQUIRE(r.mode == OPMODE_YSF);
    r.run(200);
    REQUIRE(r.mode == OPMODE_DETECT);
}

TEST_CASE("A signal without a digital mode is FM", "[rxall]")
{
    radio r(OPMODE_DMR);

    r.in.carrier = true;
    r.run(900);
    REQUIRE(r.mode == OPMODE_DETECT);
    r.run(200);
    REQUIRE(r.mode == OPMODE_FM);
    r.in.heard = true;
    r.run(5000);

    // The next one may be digital
    r.in.heard = false;
    r.in.carrier = false;
    r.run(20);
    REQUIRE(r.mode == OPMODE_DETECT);

    SECTION("An answer in FM is heard sooner")
    {
        r.run(1000);
        r.in.carrier = true;
        r.run(320);
        REQUIRE(r.mode == OPMODE_FM);
    }
    SECTION("Later the search has its time again")
    {
        r.run(5000);
        r.in.carrier = true;
        r.run(900);
        REQUIRE(r.mode == OPMODE_DETECT);
    }
    SECTION("FM turned off")
    {
        r.in.fm = RX_ALL_FM_OFF;
        r.in.carrier = true;
        r.run(60000);
        REQUIRE(r.mode == OPMODE_DETECT);
    }
}

TEST_CASE("FM with another tone is not tried again and again", "[rxall]")
{
    radio r(OPMODE_FM);

    r.in.carrier = true;
    r.run(1100);
    REQUIRE(r.mode == OPMODE_FM);
    r.run(2100);
    REQUIRE(r.mode == OPMODE_DETECT);
    r.run(60000);
    REQUIRE(r.mode == OPMODE_DETECT);

    // The next signal has its chance
    r.in.carrier = false;
    r.run(100);
    r.in.carrier = true;
    r.run(1100);
    REQUIRE(r.mode == OPMODE_FM);
}

TEST_CASE("A repeater without a call", "[rxall]")
{
    radio r(OPMODE_FM);

    r.in.carrier = true;
    r.find(OPMODE_DMR);
    r.run(2100);
    REQUIRE(r.mode == OPMODE_DETECT);
    r.find(OPMODE_DMR);
    r.run(60000);
    REQUIRE(r.mode == OPMODE_DMR);

    r.in.carrier = false;
    r.run(3100);
    REQUIRE(r.mode == OPMODE_DETECT);
}

TEST_CASE("Chance found in noise does not last", "[rxall]")
{
    radio r(OPMODE_FM);

    r.find(OPMODE_P25);
    REQUIRE(r.mode == OPMODE_P25);
    r.run(2100);
    REQUIRE(r.mode == OPMODE_DETECT);
}

TEST_CASE("The radio transmits in the mode of the channel", "[rxall]")
{
    radio r(OPMODE_M17);

    r.in.carrier = true;
    r.find(OPMODE_DMR);
    r.in.heard = true;
    r.run(1000);
    REQUIRE(r.mode == OPMODE_DMR);

    // Also while something else is received
    r.in.used = true;
    r.run(10);
    REQUIRE(r.mode == OPMODE_M17);
    r.run(30000);
    REQUIRE(r.mode == OPMODE_M17);

    r.in.used = false;
    r.in.carrier = false;
    r.in.heard = false;
    r.in.hold = RX_ALL_HOLD_1S;
    r.run(900);
    REQUIRE(r.mode == OPMODE_M17);
    r.run(200);
    REQUIRE(r.mode == OPMODE_DETECT);
}

TEST_CASE("DMR keeps the vocoder of the channel", "[rxall]")
{
    radio codec2(OPMODE_DMR2);
    codec2.find(OPMODE_DMR);
    REQUIRE(codec2.mode == OPMODE_DMR2);

    radio other(OPMODE_NXDN);
    other.find(OPMODE_DMR);
    REQUIRE(other.mode == OPMODE_DMR);
}

TEST_CASE("Modes of channels that receive all", "[rxall]")
{
    REQUIRE(rxAll_isFor(OPMODE_FM));
    REQUIRE(rxAll_isFor(OPMODE_P25));
    REQUIRE_FALSE(rxAll_isFor(OPMODE_APRS));
    REQUIRE_FALSE(rxAll_isFor(OPMODE_SCOPE));
    REQUIRE_FALSE(rxAll_isFor(OPMODE_NONE));
}

TEST_CASE("FM waits for the answer to the user", "[rxall]")
{
    radio r(OPMODE_FM);

    r.in.used = true;
    r.run(1000);
    r.in.used = false;
    r.run(2900);
    REQUIRE(r.mode == OPMODE_FM);

    // It comes, and ends
    r.in.carrier = true;
    r.in.heard = true;
    r.run(1000);
    REQUIRE(r.mode == OPMODE_FM);
    r.in.carrier = false;
    r.in.heard = false;
    r.run(20);
    REQUIRE(r.mode == OPMODE_DETECT);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdlib>

#include "protocols/data/dmr_gps_info.h"

using LC = std::array<uint8_t, DMR_GPS_INFO_LC_BYTES>;

TEST_CASE("GPS Info link control reads exact steps", "[dmr][gps]")
{
    struct dmrGpsInfo info;

    // Longitude 2^23 steps: 90 degrees east. Latitude 2^22: 45 north.
    const LC east = { 0x08, 0, 0x04, 0x80, 0x00, 0x00, 0x40, 0x00, 0x00 };
    REQUIRE(dmrGpsInfo_decode(east.data(), &info));
    REQUIRE(info.longitude == 90000000);
    REQUIRE(info.latitude == 45000000);

    // -2^24 steps: 180 west, the sign in octet 2. -2^23: the south pole.
    const LC west = { 0x08, 0, 0x01, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00 };
    REQUIRE(dmrGpsInfo_decode(west.data(), &info));
    REQUIRE(info.longitude == -180000000);
    REQUIRE(info.latitude == -90000000);

    // One step west and south of zero: 360 / 2^25 degrees
    const LC step = { 0x08, 0, 0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    REQUIRE(dmrGpsInfo_decode(step.data(), &info));
    REQUIRE(info.longitude == -11);
    REQUIRE(info.latitude == -11);
}

TEST_CASE("Other link controls carry no position", "[dmr][gps]")
{
    struct dmrGpsInfo info;
    LC lc = { 0x08, 0, 0x0E, 0, 0, 0, 0, 0, 0 };

    REQUIRE(dmrGpsInfo_decode(lc.data(), &info) == false);
    lc[8] = 1;
    REQUIRE(dmrGpsInfo_decode(lc.data(), &info));
    lc[0] = 0x04;
    REQUIRE(dmrGpsInfo_decode(lc.data(), &info) == false);
    lc[0] = 0x08;
    lc[1] = 0x10;
    REQUIRE(dmrGpsInfo_decode(lc.data(), &info) == false);
}

TEST_CASE("GPS Info link control round trip", "[dmr][gps]")
{
    const std::array<struct dmrGpsInfo, 5> places = { {
        { 50087000, 14421000 },
        { -33856800, 151215300 },
        { 40689200, -74044500 },
        { 89999999, 179999980 },
        { -90000000, -180000000 },
    } };

    for (const auto &place : places) {
        LC lc;
        struct dmrGpsInfo back;
        dmrGpsInfo_encode(&place, lc.data());
        REQUIRE((lc[2] >> 1) == 7);
        REQUIRE(dmrGpsInfo_decode(lc.data(), &back));
        // Half a step, and one at the pole
        REQUIRE(std::abs(back.latitude - place.latitude) <= 11);
        REQUIRE(std::abs(back.longitude - place.longitude) <= 6);
    }
}

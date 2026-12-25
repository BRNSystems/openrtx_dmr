/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/gps.h"

/*
 * Reference grid positions computed with PROJ 9 cs2cs
 * (+proj=utm +datum=WGS84), truncated to the metre. The single precision
 * projection is allowed TOLERANCE metres from them.
 */
static constexpr uint32_t TOLERANCE = 2;

struct reference {
    int32_t lat;
    int32_t lon;
    uint32_t easting;
    uint32_t northing;
    uint8_t zone;
    char band;
    const char *square;
};

static constexpr reference REFERENCES[] = {
    { 48858260, 2294500, 448251, 5411939, 31, 'U', "DQ" },    // Paris
    { -33856800, 151215300, 334900, 6252288, 56, 'H', "LH" }, // Sydney
    { 60000000, 5000000, 276979, 6658157, 32, 'V', "KM" },    // Norway
    { 78000000, 15000000, 500000, 8658369, 33, 'X', "WG" },   // Svalbard
    { 38889500, -77035300, 323478, 4306483, 18, 'S', "UJ" },  // Washington
    { 0, 3000000, 500000, 0, 31, 'N', "EA" },                 // Equator
    { -45000000, -67000000, 657630, 5015103, 19, 'G', "FL" }, // Patagonia
};

static bool near(const uint32_t value, const uint32_t expected)
{
    return (value + TOLERANCE >= expected) && (value <= expected + TOLERANCE);
}

TEST_CASE("UTM from WGS84 at reference points", "[gps][utm]")
{
    for (const reference &ref : REFERENCES) {
        struct utmCoord utm;

        INFO("lat " << ref.lat << " lon " << ref.lon);
        REQUIRE(gps_toUtm(ref.lat, ref.lon, &utm) == 0);
        REQUIRE(utm.zone == ref.zone);
        REQUIRE(utm.band == ref.band);
        REQUIRE(near(utm.easting, ref.easting));
        REQUIRE(near(utm.northing, ref.northing));
    }
}

TEST_CASE("MGRS 100 km square letters", "[gps][mgrs]")
{
    for (const reference &ref : REFERENCES) {
        struct utmCoord utm;
        char letters[3];

        utm.easting = ref.easting;
        utm.northing = ref.northing;
        utm.zone = ref.zone;
        utm.band = ref.band;
        gps_mgrsSquare(&utm, letters);

        INFO("lat " << ref.lat << " lon " << ref.lon);
        REQUIRE(strcmp(letters, ref.square) == 0);
    }
}

TEST_CASE("UTM outside 80S to 84N", "[gps][utm]")
{
    struct utmCoord utm;

    REQUIRE(gps_toUtm(84000001, 0, &utm) == -ERANGE);
    REQUIRE(gps_toUtm(-80000001, 0, &utm) == -ERANGE);
    REQUIRE(gps_toUtm(84000000, 0, &utm) == 0);
    REQUIRE(utm.band == 'X');
    REQUIRE(gps_toUtm(-80000000, 0, &utm) == 0);
    REQUIRE(utm.band == 'C');
}

TEST_CASE("UTM zone edges", "[gps][utm]")
{
    struct utmCoord utm;

    // A meridian on a zone edge belongs to the zone east of it.
    REQUIRE(gps_toUtm(-45000000, -66000000, &utm) == 0);
    REQUIRE(utm.zone == 20);
    REQUIRE(gps_toUtm(0, 180000000, &utm) == 0);
    REQUIRE(utm.zone == 1);
    REQUIRE(gps_toUtm(0, -180000000, &utm) == 0);
    REQUIRE(utm.zone == 1);
}

TEST_CASE("Degrees, minutes and seconds", "[gps][dms]")
{
    struct dmsCoord dms;

    gps_toDms(48858260, &dms);
    REQUIRE(!dms.negative);
    REQUIRE(dms.degrees == 48);
    REQUIRE(dms.minutes == 51);
    REQUIRE(dms.tenths == 297);

    gps_toDms(-77035300, &dms);
    REQUIRE(dms.negative);
    REQUIRE(dms.degrees == 77);
    REQUIRE(dms.minutes == 2);
    REQUIRE(dms.tenths == 70);

    gps_toDms(-179999999, &dms);
    REQUIRE(dms.degrees == 179);
    REQUIRE(dms.minutes == 59);
    REQUIRE(dms.tenths == 599);
}

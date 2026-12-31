/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/zone_place.h"

static constexpr int32_t LAT = 48000000;
static constexpr int32_t LON = 17000000;
static constexpr int32_t KM_NORTH = 8993; ///< Millionths of a degree.

static struct zonePlace place;

static int parse(std::string line)
{
    return zonePlace_parseLine(&line[0], &place);
}

static struct zonePlace makePlace(const char *zone, int32_t kmNorth,
                                  uint32_t radius)
{
    struct zonePlace made = {};

    made.latitude = LAT + (kmNorth * KM_NORTH);
    made.longitude = LON;
    made.radius = radius;
    strcpy(made.zone, zone);
    return made;
}

TEST_CASE("Lines of the zone places", "[zoneplace]")
{
    REQUIRE(parse("\"Home, all\",48.1486,-17.1077,2.5") == 0);
    REQUIRE(std::string(place.zone) == "Home, all");
    REQUIRE(place.latitude == 48148600);
    REQUIRE(place.longitude == -17107700);
    REQUIRE(place.radius == 2500);
    REQUIRE(parse("A,48,17,0.1") == 0);
    REQUIRE(place.radius == 100);

    REQUIRE(parse("zone,lat,lon,radius_km") == 1);
    REQUIRE(parse("") == 1);
    for (const char *line :
         { "A,48,17", "A,48,17,", "A,48,17,0", "A,48,17,1000", "A,48,17,-1",
           "A,48,17,5km", "A,91,17,5", "A,48,181,5", ",48,17,5",
           "A,48,17,0.05" }) {
        INFO(line);
        REQUIRE(parse(line) == -EINVAL);
    }
}

TEST_CASE("Radii go up and down a series", "[zoneplace]")
{
    REQUIRE(zonePlace_nextRadius(10000, true) == 20000);
    REQUIRE(zonePlace_nextRadius(10000, false) == 5000);
    REQUIRE(zonePlace_nextRadius(12345, true) == 20000);
    REQUIRE(zonePlace_nextRadius(12345, false) == 10000);
    REQUIRE(zonePlace_nextRadius(500, false) == 500);
    REQUIRE(zonePlace_nextRadius(200000, true) == 200000);
    REQUIRE(zonePlace_nextRadius(999000, true) == 999000);
}

TEST_CASE("The edge of an area has a hysteresis", "[zoneplace]")
{
    const struct zonePlace area = makePlace("A", 0, 10000);
    const int32_t near = LAT + (9 * KM_NORTH);
    const int32_t edge = LAT + (21 * KM_NORTH / 2);
    const int32_t far = LAT + (12 * KM_NORTH);

    REQUIRE(zonePlace_contains(&area, near, LON, false));
    REQUIRE_FALSE(zonePlace_contains(&area, edge, LON, false));
    REQUIRE(zonePlace_contains(&area, edge, LON, true));
    REQUIRE_FALSE(zonePlace_contains(&area, far, LON, true));
}

TEST_CASE("Places are kept in the file and looked up", "[zoneplace]")
{
    char cwd[PATH_MAX];
    REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
    std::string dir = std::string(cwd) + "/zone_place_test_XXXXXX";
    REQUIRE(mkdtemp(&dir[0]) != nullptr);
    setenv("XDG_STATE_HOME", dir.c_str(), 1);
    nvm_init();
    REQUIRE(fs_format() == 0);

    char found[ZONE_NAME_SIZE] = "";
    std::unique_ptr<zonePlaceList> list(new zonePlaceList);
    REQUIRE(zonePlace_load(list.get()) == 0);
    REQUIRE(zonePlace_look(LAT, LON, "", found) == 0);

    struct zonePlace area = makePlace("Region", 0, 50000);
    REQUIRE(zonePlace_set(list.get(), &area) == 0);
    area = makePlace("Town, old", 5, 2500);
    REQUIRE(zonePlace_set(list.get(), &area) == 0);
    area = makePlace("Gone", 0, 1000);
    REQUIRE(zonePlace_set(list.get(), &area) == 0);
    REQUIRE(zonePlace_remove(list.get(), "Gone"));
    REQUIRE_FALSE(zonePlace_remove(list.get(), "Gone"));
    REQUIRE(list->count == 2);
    REQUIRE(zonePlace_save(list.get()) == 0);

    REQUIRE(zonePlace_load(list.get()) == 0);
    REQUIRE(list->count == 2);
    REQUIRE(list->skipped == 0);
    const struct zonePlace *town = zonePlace_find(list.get(), "Town, old");
    REQUIRE(town != nullptr);
    REQUIRE(town->radius == 2500);
    REQUIRE(town->latitude == LAT + (5 * KM_NORTH));

    // The smallest area counts, whatever its place in the file
    REQUIRE(zonePlace_look(LAT, LON, "", found) == 1);
    REQUIRE(std::string(found) == "Region");
    REQUIRE(zonePlace_look(LAT + (5 * KM_NORTH), LON, "Region", found) == 1);
    REQUIRE(std::string(found) == "Town, old");
    REQUIRE(zonePlace_look(LAT + (70 * KM_NORTH), LON, "Region", found) == 0);

    // As many as there is room for
    for (int i = 2; i < static_cast<int>(ZONE_PLACES_MAX); i++) {
        area = makePlace(std::to_string(i).c_str(), i, 1000);
        REQUIRE(zonePlace_set(list.get(), &area) == 0);
    }
    area = makePlace("One more", 0, 1000);
    REQUIRE(zonePlace_set(list.get(), &area) == -ENOSPC);
    area = makePlace("Region", 0, 1000);
    REQUIRE(zonePlace_set(list.get(), &area) == 0);
}

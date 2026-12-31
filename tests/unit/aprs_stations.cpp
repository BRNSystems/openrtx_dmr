/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstring>

#include "core/aprs_stations.h"

static struct aprs_station station(const char *callsign, const uint32_t heard)
{
    struct aprs_station s = {};
    std::snprintf(s.callsign, sizeof(s.callsign), "%s", callsign);
    s.heard = heard;
    return s;
}

TEST_CASE("APRS station list keeps the newest first", "[aprs][stations]")
{
    struct aprs_station_list list;
    aprsStations_init(&list);

    struct aprs_station a = station("N0CALL-9", 1U);
    a.hasPosition = true;
    a.latitude = 48000000;
    a.longitude = 17000000;
    std::snprintf(a.comment, sizeof(a.comment), "mobile");
    aprsStations_update(&list, &a);
    struct aprs_station b = station("OK1ABC", 2U);
    aprsStations_update(&list, &b);
    REQUIRE(list.count == 2U);
    REQUIRE(std::strcmp(list.stations[0].callsign, "OK1ABC") == 0);

    SECTION("A station heard again moves up and keeps its position")
    {
        struct aprs_station again = station("N0CALL-9", 3U);
        aprsStations_update(&list, &again);
        REQUIRE(list.count == 2U);
        REQUIRE(std::strcmp(list.stations[0].callsign, "N0CALL-9") == 0);
        REQUIRE(list.stations[0].heard == 3U);
        REQUIRE(list.stations[0].hasPosition);
        REQUIRE(list.stations[0].latitude == 48000000);
        REQUIRE(std::strcmp(list.stations[0].comment, "mobile") == 0);
        REQUIRE(std::strcmp(list.stations[1].callsign, "OK1ABC") == 0);
    }

    SECTION("The oldest station is replaced when the list is full")
    {
        for (uint32_t i = 0; i < APRS_STATIONS_MAX; i++) {
            char call[APRS_STATION_CALL_SIZE];
            std::snprintf(call, sizeof(call), "ST%u", (unsigned)i);
            struct aprs_station s = station(call, 10U + i);
            aprsStations_update(&list, &s);
        }
        REQUIRE(list.count == APRS_STATIONS_MAX);
        for (size_t i = 0; i < list.count; i++) {
            REQUIRE(std::strcmp(list.stations[i].callsign, "N0CALL-9") != 0);
            REQUIRE(std::strcmp(list.stations[i].callsign, "OK1ABC") != 0);
        }
        char newest[APRS_STATION_CALL_SIZE];
        std::snprintf(newest, sizeof(newest), "ST%u",
                      (unsigned)(APRS_STATIONS_MAX - 1U));
        REQUIRE(std::strcmp(list.stations[0].callsign, newest) == 0);
    }
}

TEST_CASE("The stations this radio heard", "[aprs][stations]")
{
    struct aprs_station found;
    REQUIRE_FALSE(aprsStations_get(0, &found));

    const struct aprs_station a = station("N0CALL-9", 1U);
    const struct aprs_station b = station("OK1ABC", 2U);
    aprsStations_heard(&a);
    aprsStations_heard(&b);
    REQUIRE(aprsStations_list()->count == 2U);
    REQUIRE(aprsStations_get(1, &found));
    REQUIRE(std::strcmp(found.callsign, "N0CALL-9") == 0);
    REQUIRE_FALSE(aprsStations_get(2, &found));
}

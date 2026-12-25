/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "core/aprs_digi.h"

static const struct ax25_address OWN = { { "OM1DIG" }, 0U, false };
static const struct ax25_address DESTINATION = { { "APRS" }, 0U, false };
static const struct ax25_address SOURCE = { { "N0CALL" }, 9U, false };
static const uint8_t INFO[] = { '>', 'h', 'i' };
static constexpr uint32_t T0 = 1000U;

static struct ax25_path makePath(const char *first, const uint8_t firstSsid,
                                 const char *second, const uint8_t secondSsid)
{
    struct ax25_path path = {};
    std::strcpy(path.address[0].callsign, first);
    path.address[0].ssid = firstSsid;
    path.length = 1U;
    if (second != nullptr) {
        std::strcpy(path.address[1].callsign, second);
        path.address[1].ssid = secondSsid;
        path.length = 2U;
    }
    return path;
}

static bool process(struct aprs_digi *digi, const enum aprsDigi mode,
                    struct ax25_path *path, const uint32_t now)
{
    return aprsDigi_process(digi, mode, &OWN, &DESTINATION, &SOURCE, path, INFO,
                            sizeof(INFO), now);
}

TEST_CASE("APRS fill-in digipeater repeats WIDE1-1 only", "[aprs][digi]")
{
    struct aprs_digi digi;
    aprsDigi_init(&digi);

    struct ax25_path path = makePath("WIDE1", 1U, "WIDE2", 1U);
    REQUIRE_FALSE(process(&digi, APRS_DIGI_OFF, &path, T0));
    REQUIRE(process(&digi, APRS_DIGI_FILL_IN, &path, T0));
    REQUIRE(path.length == 2U);
    REQUIRE(std::strcmp(path.address[0].callsign, "OM1DIG") == 0);
    REQUIRE(path.address[0].repeated);
    REQUIRE(std::strcmp(path.address[1].callsign, "WIDE2") == 0);
    REQUIRE_FALSE(path.address[1].repeated);

    struct ax25_path wide2 = makePath("WIDE2", 2U, nullptr, 0U);
    aprsDigi_init(&digi);
    REQUIRE_FALSE(process(&digi, APRS_DIGI_FILL_IN, &wide2, T0));
    REQUIRE(wide2.address[0].ssid == 2U);
}

TEST_CASE("APRS WIDEn-N digipeater decrements and traces", "[aprs][digi]")
{
    struct aprs_digi digi;
    aprsDigi_init(&digi);

    struct ax25_path path = makePath("WIDE2", 2U, nullptr, 0U);
    REQUIRE(process(&digi, APRS_DIGI_WIDE, &path, T0));
    REQUIRE(path.length == 2U);
    REQUIRE(std::strcmp(path.address[0].callsign, "OM1DIG") == 0);
    REQUIRE(path.address[0].repeated);
    REQUIRE(std::strcmp(path.address[1].callsign, "WIDE2") == 0);
    REQUIRE(path.address[1].ssid == 1U);

    struct ax25_path last = makePath("WIDE2", 1U, nullptr, 0U);
    aprsDigi_init(&digi);
    REQUIRE(process(&digi, APRS_DIGI_WIDE, &last, T0));
    REQUIRE(last.length == 1U);
    REQUIRE(std::strcmp(last.address[0].callsign, "OM1DIG") == 0);

    struct ax25_path tooFar = makePath("WIDE3", 3U, nullptr, 0U);
    REQUIRE_FALSE(process(&digi, APRS_DIGI_WIDE, &tooFar, T0));

    struct ax25_path used = makePath("WIDE1", 1U, nullptr, 0U);
    used.address[0].repeated = true;
    REQUIRE_FALSE(process(&digi, APRS_DIGI_WIDE, &used, T0));
}

TEST_CASE("APRS digipeater drops duplicates for 30 s", "[aprs][digi]")
{
    struct aprs_digi digi;
    aprsDigi_init(&digi);

    struct ax25_path path = makePath("WIDE1", 1U, nullptr, 0U);
    REQUIRE(process(&digi, APRS_DIGI_FILL_IN, &path, T0));

    struct ax25_path again = makePath("WIDE1", 1U, nullptr, 0U);
    REQUIRE_FALSE(process(&digi, APRS_DIGI_FILL_IN, &again, T0 + 1000U));
    REQUIRE(std::strcmp(again.address[0].callsign, "WIDE1") == 0);
    REQUIRE(process(&digi, APRS_DIGI_FILL_IN, &again, T0 + APRS_DIGI_DUPE_MS));

    struct ax25_path own = makePath("WIDE1", 1U, nullptr, 0U);
    REQUIRE_FALSE(aprsDigi_process(&digi, APRS_DIGI_WIDE, &OWN, &DESTINATION,
                                   &OWN, &own, INFO, sizeof(INFO), T0));
}

TEST_CASE("APRS digipeater repeats a frame addressed to it", "[aprs][digi]")
{
    struct aprs_digi digi;
    aprsDigi_init(&digi);

    struct ax25_path path = makePath("OM1DIG", 0U, "WIDE2", 1U);
    REQUIRE(process(&digi, APRS_DIGI_FILL_IN, &path, T0));
    REQUIRE(path.address[0].repeated);
    REQUIRE_FALSE(path.address[1].repeated);
}

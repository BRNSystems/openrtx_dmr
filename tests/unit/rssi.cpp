/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "core/rssi.h"
#include "core/utils.h"

static constexpr freq_t VHF_FREQ = 145500000;
static constexpr freq_t UHF_FREQ = 433500000;

static bool sUnitIs(const rssi_t dbm, const char *expected)
{
    char buf[RSSI_SUNIT_NAME_SIZE];
    rssi_sUnitName(dbm, buf);
    return strcmp(buf, expected) == 0;
}

TEST_CASE("RSSI S-unit names", "[rssi]")
{
    REQUIRE(sUnitIs(-140, "S0"));
    REQUIRE(sUnitIs(-127, "S0"));
    REQUIRE(sUnitIs(-121, "S1"));
    REQUIRE(sUnitIs(-110, "S2"));
    REQUIRE(sUnitIs(-109, "S3"));
    REQUIRE(sUnitIs(-74, "S8"));
    REQUIRE(sUnitIs(-73, "S9"));
    REQUIRE(sUnitIs(-72, "S9+1"));
    REQUIRE(sUnitIs(-63, "S9+10"));
    REQUIRE(sUnitIs(-13, "S9+60"));
    REQUIRE(sUnitIs(0, "S9+60"));
}

TEST_CASE("RSSI S-unit names agree with the meter up to S9", "[rssi]")
{
    for (rssi_t dbm = -121; dbm <= -73; dbm++) {
        char buf[RSSI_SUNIT_NAME_SIZE];
        rssi_sUnitName(dbm, buf);
        REQUIRE(buf[1] - '0' == rssiToSlevel(dbm));
    }
}

TEST_CASE("RSSI S-meter scale", "[rssi]")
{
    char buf[RSSI_SUNIT_NAME_SIZE];

    REQUIRE(rssi_sMeterLevel(-73, SMETER_S9_73) == -73);
    REQUIRE(rssi_sMeterLevel(-93, SMETER_S9_93) == -73);
    REQUIRE(rssi_sMeterLevel(-93, 7) == -93);

    rssi_sUnitName(rssi_sMeterLevel(-93, SMETER_S9_93), buf);
    REQUIRE(strcmp(buf, "S9") == 0);
    rssi_sUnitName(rssi_sMeterLevel(-99, SMETER_S9_93), buf);
    REQUIRE(strcmp(buf, "S8") == 0);
    REQUIRE(rssiToSlevel(rssi_sMeterLevel(-93, SMETER_S9_93)) == 9);
}

TEST_CASE("RSSI old squelch levels map to the old formula", "[rssi]")
{
    REQUIRE(rssi_sqlFromLevel(0) == -127);
    REQUIRE(rssi_sqlFromLevel(4) == -110);
    REQUIRE(rssi_sqlFromLevel(15) == -61);
    REQUIRE(rssi_sqlFromLevel(200) == -61);

    for (uint8_t level = 0; level <= RSSI_SQL_LEVELS; level++) {
        const int8_t dbm = rssi_sqlFromLevel(level);
        REQUIRE(dbm == -127 + (level * 66) / 15);
        REQUIRE(rssi_sqlToLevel(dbm) == level);
    }
}

TEST_CASE("RSSI squelch steps stop at the ends", "[rssi]")
{
    REQUIRE(rssi_sqlStep(-110, 1) == -109);
    REQUIRE(rssi_sqlStep(-110, -1) == -111);
    REQUIRE(rssi_sqlStep(RSSI_SQL_MAX, 1) == RSSI_SQL_MAX);
    REQUIRE(rssi_sqlStep(RSSI_SQL_MIN, -1) == RSSI_SQL_MIN);
    REQUIRE(rssi_sqlToLevel(-128) == 0);
    REQUIRE(rssi_sqlToLevel(-60) == 15);
}

TEST_CASE("RSSI squelch hysteresis", "[rssi]")
{
    for (uint8_t hyst = 1; hyst <= 4; hyst++) {
        // Closed: opens only above the level plus the hysteresis
        REQUIRE_FALSE(rssi_sqlUpdate(false, -110 + hyst, -110, hyst));
        REQUIRE(rssi_sqlUpdate(false, -110 + hyst + 1, -110, hyst));
        // Open: closes only below the level less the hysteresis
        REQUIRE(rssi_sqlUpdate(true, -110 - hyst, -110, hyst));
        REQUIRE_FALSE(rssi_sqlUpdate(true, -110 - hyst - 1, -110, hyst));
        // At the level the state does not change
        REQUIRE(rssi_sqlUpdate(true, -110, -110, hyst));
        REQUIRE_FALSE(rssi_sqlUpdate(false, -110, -110, hyst));
    }
}

TEST_CASE("RSSI settings from before the dBm squelch", "[rssi]")
{
    SECTION("Erased fields")
    {
        int8_t sql = -1;
        int8_t vhf = -1;
        int8_t uhf = -1;
        rssi_checkSettings(&sql, 4, &vhf, &uhf);
        REQUIRE(sql == -110);
        REQUIRE(vhf == -1);
        REQUIRE(uhf == -1);
    }

    SECTION("Values out of range")
    {
        int8_t sql = 0;
        int8_t vhf = 51;
        int8_t uhf = -51;
        rssi_checkSettings(&sql, 15, &vhf, &uhf);
        REQUIRE(sql == -61);
        REQUIRE(vhf == 0);
        REQUIRE(uhf == 0);
    }

    SECTION("Valid values are kept")
    {
        int8_t sql = -100;
        int8_t vhf = 50;
        int8_t uhf = -50;
        rssi_checkSettings(&sql, 4, &vhf, &uhf);
        REQUIRE(sql == -100);
        REQUIRE(vhf == 50);
        REQUIRE(uhf == -50);
    }
}

TEST_CASE("RSSI offset of the band of the RX frequency", "[rssi]")
{
    REQUIRE(rssi_bandOffset(VHF_FREQ, 3, -4) == 3);
    REQUIRE(rssi_bandOffset(UHF_FREQ, 3, -4) == -4);
    REQUIRE(rssi_bandOffset(299999999, 3, -4) == 3);
    REQUIRE(rssi_bandOffset(300000000, 3, -4) == -4);
}

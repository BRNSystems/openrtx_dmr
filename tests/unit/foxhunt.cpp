/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "core/foxhunt.h"

static constexpr rssi_t SQUELCH = -110;
static constexpr int32_t MICRODEG = 1000000;

static gps_t fixAt(const int32_t lat, const int32_t lon)
{
    gps_t gps;
    memset(&gps, 0, sizeof(gps));
    gps.fix_quality = FIX_QUALITY_GPS;
    gps.latitude = lat;
    gps.longitude = lon;
    return gps;
}

TEST_CASE("Fox hunt pitch follows the level", "[foxhunt]")
{
    uint16_t low;
    uint16_t high;
    foxhunt_pitchRange(FOXHUNT_PITCH_DEFAULT, &low, &high);
    REQUIRE(low == 400);
    REQUIRE(high == 1600);

    REQUIRE(foxhunt_pitch(SQUELCH - 1, SQUELCH, -40, 0) == 0);
    REQUIRE(foxhunt_pitch(SQUELCH, SQUELCH, -40, 0) == 400);
    REQUIRE(foxhunt_pitch(-40, SQUELCH, -40, 0) == 1600);
    REQUIRE(foxhunt_pitch(-20, SQUELCH, -40, 0) == 1600);
    // Half way from -110 to -40 dBm
    REQUIRE(foxhunt_pitch(-75, SQUELCH, -40, 0) == 1000);

    // Rising with the level, never falling
    uint16_t last = 0;
    for (rssi_t dbm = SQUELCH; dbm <= 0; dbm++) {
        const uint16_t pitch = foxhunt_pitch(dbm, SQUELCH, -40, 0);
        REQUIRE(pitch >= last);
        last = pitch;
    }

    // A squelch above the top of the scale: high pitch once open
    REQUIRE(foxhunt_pitch(-30, -35, -40, 0) == 1600);
    REQUIRE(foxhunt_pitch(-36, -35, -40, 0) == 0);
}

TEST_CASE("Fox hunt pitch ranges from settings indices", "[foxhunt]")
{
    REQUIRE(foxhunt_pitchRangeCount() == 3);
    REQUIRE(foxhunt_pitch(SQUELCH, SQUELCH, -40, 1) == 600);
    REQUIRE(foxhunt_pitch(-40, SQUELCH, -40, 2) == 3000);
    // An erased settings field: the default range
    REQUIRE(foxhunt_pitch(SQUELCH, SQUELCH, -40, 3) == 400);
}

TEST_CASE("Fox hunt maximum and its position", "[foxhunt]")
{
    struct foxhunt fox;
    foxhunt_reset(&fox);
    REQUIRE_FALSE(fox.hasMax);

    const gps_t here = fixAt(45 * MICRODEG, 9 * MICRODEG);
    gps_t noFix = here;
    noFix.fix_quality = FIX_QUALITY_NO_FIX;

    REQUIRE(foxhunt_update(&fox, -100, &here));
    REQUIRE(fox.max == -100);
    REQUIRE(fox.hasMaxPos);
    REQUIRE(fox.maxLat == 45 * MICRODEG);

    REQUIRE_FALSE(foxhunt_update(&fox, -100, &here));
    REQUIRE_FALSE(foxhunt_update(&fox, -120, &here));

    // A new maximum without a fix drops the old position
    REQUIRE(foxhunt_update(&fox, -90, &noFix));
    REQUIRE(fox.max == -90);
    REQUIRE_FALSE(fox.hasMaxPos);

    REQUIRE(foxhunt_update(&fox, -80, NULL));
    REQUIRE_FALSE(fox.hasMaxPos);

    foxhunt_reset(&fox);
    REQUIRE(foxhunt_update(&fox, -127, NULL));
    REQUIRE(fox.max == -127);
}

TEST_CASE("Fox hunt beeps every 0.6 s", "[foxhunt]")
{
    struct foxhunt fox;
    foxhunt_reset(&fox);

    REQUIRE(foxhunt_beepDue(&fox, 1000, 600));
    REQUIRE_FALSE(foxhunt_beepDue(&fox, 1100, 600));
    REQUIRE_FALSE(foxhunt_beepDue(&fox, 1599, 600));
    REQUIRE(foxhunt_beepDue(&fox, 1600, 600));
    // Late by a long time: one beep, then the period again
    REQUIRE(foxhunt_beepDue(&fox, 9000, 600));
    REQUIRE_FALSE(foxhunt_beepDue(&fox, 9100, 600));
    REQUIRE(foxhunt_beepDue(&fox, 9600, 600));
}

TEST_CASE("Fox hunt variant tables", "[foxhunt]")
{
    REQUIRE(foxhunt_topCount() == 4);
    REQUIRE(foxhunt_topDbm(FOXHUNT_TOP_DEFAULT) == -40);
    REQUIRE(foxhunt_topDbm(3) == -60);
    REQUIRE(foxhunt_topDbm(9) == -40);
    REQUIRE(foxhunt_periodCount() == 4);
    REQUIRE(foxhunt_periodMs(FOXHUNT_PERIOD_DEFAULT) == 600);
    REQUIRE(foxhunt_periodMs(1) == 300);
    REQUIRE(foxhunt_volumeCount() == 5);
    REQUIRE(foxhunt_volume(FOXHUNT_VOLUME_DEFAULT) == FOXHUNT_VOLUME_FOLLOW);
    REQUIRE(foxhunt_volume(4) == 100);

    // A lower top: the highest pitch is reached earlier
    REQUIRE(foxhunt_pitch(-60, SQUELCH, -60, 0) == 1600);
    REQUIRE(foxhunt_pitch(-85, SQUELCH, -60, 0) == 1000);

    struct foxhunt fox;
    foxhunt_reset(&fox);
    REQUIRE(foxhunt_beepDue(&fox, 0, 1500));
    REQUIRE_FALSE(foxhunt_beepDue(&fox, 1499, 1500));
    REQUIRE(foxhunt_beepDue(&fox, 1500, 1500));
}

static uint16_t hear(struct foxhuntEar &ear, const rssi_t level)
{
    // A few levels with some noise between two tones
    foxhunt_earAdd(&ear, level - 1);
    foxhunt_earAdd(&ear, level);
    foxhunt_earAdd(&ear, level + 1);
    return foxhunt_earPitch(&ear, -110, 0);
}

TEST_CASE("Fox hunt tone follows small changes", "[foxhunt]")
{
    struct foxhuntEar ear = {};

    REQUIRE(foxhunt_earPitch(&ear, -110, 0) == 0); // No level yet
    REQUIRE(hear(ear, -80) == 1000);               // The middle

    // Once around: 12 dB between front and back use the whole range
    REQUIRE(hear(ear, -74) == 1600);
    REQUIRE(hear(ear, -86) == 400);
    const uint16_t side = hear(ear, -80);
    REQUIRE(side > 950);
    REQUIRE(side < 1050);
    REQUIRE(hear(ear, -79) > side + 80);

    // A pause of the transmitter is silent and changes nothing
    REQUIRE(hear(ear, -120) == 0);
    REQUIRE(hear(ear, -86) < 410);

    // Nearer now: the range follows within half a minute
    for (int i = 0; i < 240; i++)
        hear(ear, -40);
    REQUIRE(hear(ear, -46) < 1250);
    for (int i = 0; i < 1000; i++)
        hear(ear, -40);
    REQUIRE(hear(ear, -46) < 420);
}

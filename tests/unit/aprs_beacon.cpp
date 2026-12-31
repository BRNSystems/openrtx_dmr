/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "core/aprs_beacon.h"

static constexpr uint32_t SECOND = 1000;
static constexpr uint32_t MINUTE = 60 * SECOND;
static constexpr double METRES_PER_DEGREE = 111195.0;
static constexpr double PI = 3.14159265358979;

/**
 * A radio on its way: one step a second, every beacon due is sent.
 */
struct Track {
    struct Sent {
        uint32_t at;
        enum aprsBeaconReason reason;
    };

    struct aprsBeaconMemory last = {};
    struct aprsBeaconPlan plan = {};
    struct aprsFix fix = {};
    uint32_t now;
    double north = 0.0;
    double east = 0.0;
    std::vector<Sent> sent;

    explicit Track(const uint32_t start = 5000) : now(start)
    {
        fix.valid = true;
        plan.slow = APRS_SLOW_30M;
        plan.fast = APRS_FAST_2M;
    }

    void drive(const uint32_t seconds, const uint16_t speed,
               const uint16_t course = 90)
    {
        const double metres = speed / 3.6;
        fix.speed = speed;
        fix.course = (speed >= APRS_BEACON_MOVING_KMH) ?
                         course :
                         APRS_BEACON_COURSE_NONE;
        for (uint32_t i = 0; i < seconds; i++) {
            now += SECOND;
            north += metres * std::cos(course * PI / 180.0);
            east += metres * std::sin(course * PI / 180.0);
            fix.latitude = (int32_t)(north * 1e6 / METRES_PER_DEGREE);
            fix.longitude = (int32_t)(east * 1e6 / METRES_PER_DEGREE);
            const enum aprsBeaconReason reason = aprsBeacon_due(&last, &plan,
                                                                &fix, now);
            if (reason != APRS_REASON_NONE) {
                aprsBeacon_sent(&last, &fix, reason, now);
                sent.push_back({ now, reason });
            }
        }
    }

    size_t count(const enum aprsBeaconReason reason) const
    {
        size_t n = 0;
        for (const Sent &s : sent)
            n += (s.reason == reason) ? 1 : 0;
        return n;
    }

    uint32_t gap(const size_t index) const
    {
        return sent.at(index + 1).at - sent.at(index).at;
    }
};

TEST_CASE("No beacon unless one is wanted", "[aprs][beacon]")
{
    Track t;
    REQUIRE_FALSE(aprsBeacon_wanted(&t.plan));
    t.drive(7200, 50);
    REQUIRE(t.sent.empty());

    // Values of no choice are none
    t.plan.smart = APRS_SMART_NUM;
    t.plan.interval = APRS_BEACON_NUM;
    t.plan.move = APRS_MOVE_NUM;
    REQUIRE_FALSE(aprsBeacon_wanted(&t.plan));
    t.drive(60, 50);
    REQUIRE(t.sent.empty());
}

TEST_CASE("A motorway: the fast time", "[aprs][beacon]")
{
    Track t;
    t.plan.smart = APRS_SMART_CAR;
    t.drive(1801, 130);
    REQUIRE(t.sent.size() == 16);
    REQUIRE(t.sent[0].reason == APRS_REASON_FIRST);
    REQUIRE(t.count(APRS_REASON_TIME) == 15);
    REQUIRE(t.gap(3) == 2 * MINUTE);
}

TEST_CASE("Between slow and fast: about the same way", "[aprs][beacon]")
{
    Track t;
    uint8_t pace;
    t.plan.smart = APRS_SMART_CAR;

    t.fix.speed = 50;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace) == 4 * MINUTE);
    REQUIRE(pace == APRS_PACE_SPEED);
    t.fix.speed = 100;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace) == 2 * MINUTE);
    REQUIRE(pace == APRS_PACE_FAST);
    t.fix.speed = 7;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace)
            == 30 * MINUTE);
    REQUIRE(pace == APRS_PACE_SLOW);

    // Never longer than the slow time
    t.plan.slow = APRS_SLOW_5M;
    t.fix.speed = 10;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace) == 5 * MINUTE);
    t.plan.fast = APRS_FAST_5M;
    t.fix.speed = 60;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace) == 5 * MINUTE);
}

TEST_CASE("A town: beacons at the corners", "[aprs][beacon]")
{
    Track t;
    t.plan.smart = APRS_SMART_CAR;

    // Around a block, 40 km/h, a corner each 40 s, over north too
    for (int i = 0; i < 8; i++)
        t.drive(40, 40, (uint16_t)(((i * 90) % 360) + 1));
    REQUIRE(t.count(APRS_REASON_TURN) == 7);
    REQUIRE(t.count(APRS_REASON_FIRST) == 1);
    REQUIRE(t.sent.size() == 8);
}

TEST_CASE("Which turns count", "[aprs][beacon]")
{
    Track t;
    t.plan.smart = APRS_SMART_CAR;
    t.drive(20, 100, 350);
    REQUIRE(t.sent.size() == 1);

    SECTION("a bend of a motorway does not: 25 + 400 / 100 = 29 degrees")
    {
        t.drive(20, 100, 18);
        REQUIRE(t.sent.size() == 1);
    }
    SECTION("a sharper one does, over north")
    {
        t.drive(20, 100, 20);
        REQUIRE(t.sent.size() == 2);
        REQUIRE(t.sent[1].reason == APRS_REASON_TURN);
    }
    SECTION("at a low speed it has to be more: 25 + 400 / 10 = 65 degrees")
    {
        t.drive(20, 10, 50);
        REQUIRE(t.sent.size() == 1);
        t.drive(20, 10, 60);
        REQUIRE(t.sent.size() == 2);
    }
    SECTION("standing the course is noise")
    {
        t.drive(100, 2, 180);
        REQUIRE(t.sent.size() == 1);
    }
    SECTION("not without By speed")
    {
        t.plan.smart = APRS_SMART_OFF;
        t.plan.interval = APRS_BEACON_60M;
        t.drive(100, 50, 180);
        REQUIRE(t.sent.size() == 1);
    }
}

TEST_CASE("Turns are at least their time apart", "[aprs][beacon]")
{
    Track t;
    t.plan.smart = APRS_SMART_CAR;
    // A car park: circles, a quarter in 3 s
    for (int i = 0; i < 40; i++)
        t.drive(3, 15, (uint16_t)(((i * 90) % 360) + 1));
    REQUIRE(t.sent.size() > 4);
    REQUIRE(t.sent.size() <= 9);
    for (size_t i = 0; (i + 1) < t.sent.size(); i++)
        REQUIRE(t.gap(i) >= 15 * SECOND);
}

TEST_CASE("Standing still, rarer and rarer", "[aprs][beacon]")
{
    Track t;
    t.plan.interval = APRS_BEACON_10M;

    SECTION("not without the setting")
    {
        t.drive(3601, 0);
        REQUIRE(t.sent.size() == 7);
    }
    SECTION("the time doubles up to an hour")
    {
        t.plan.decay = true;
        t.drive(6 * 3600, 0);
        REQUIRE(t.sent.size() >= 6);
        REQUIRE(t.gap(0) == 10 * MINUTE);
        REQUIRE(t.gap(1) == 20 * MINUTE);
        REQUIRE(t.gap(2) == 40 * MINUTE);
        REQUIRE(t.gap(3) == 60 * MINUTE);
        REQUIRE(t.gap(4) == 60 * MINUTE);

        uint8_t pace;
        aprsBeacon_interval(&t.last, &t.plan, &t.fix, &pace);
        REQUIRE(pace == APRS_PACE_STANDING);

        // Off again: the time set counts at once
        t.sent.clear();
        t.drive(3600, 50);
        REQUIRE(t.sent.size() >= 5);
        REQUIRE(t.gap(1) == 10 * MINUTE);
    }
    SECTION("the speed a GPS shows in a house does not count")
    {
        t.plan.interval = APRS_BEACON_OFF;
        t.plan.smart = APRS_SMART_FOOT;
        t.plan.slow = APRS_SLOW_10M;
        t.plan.decay = true;
        for (int i = 0; i < 360; i++) {
            t.drive(5, 4, 90);
            t.drive(5, 4, 270);
        }
        // The turns would have been one a minute
        REQUIRE(t.count(APRS_REASON_TURN) <= 1);
        REQUIRE(t.sent.size() <= 5);
    }
    SECTION("a longer time set stays")
    {
        t.plan.interval = APRS_BEACON_60M;
        t.plan.decay = true;
        t.drive(4 * 3600, 0);
        REQUIRE(t.gap(1) == 60 * MINUTE);
    }
}

TEST_CASE("Beacons by movement", "[aprs][beacon]")
{
    Track t;
    t.plan.move = APRS_MOVE_500M;
    REQUIRE(aprsBeacon_interval(&t.last, &t.plan, &t.fix, nullptr)
            == APRS_BEACON_NEVER);
    t.drive(601, 36);
    REQUIRE(t.count(APRS_REASON_MOVE) == t.sent.size() - 1);
    REQUIRE(t.sent.size() >= 12);
    t.sent.clear();
    t.drive(7200, 0);
    REQUIRE(t.sent.size() <= 1);

    // At most every 30 s
    t.drive(301, 360);
    REQUIRE(t.sent.size() <= 11);
}

TEST_CASE("The GPS is lost and found", "[aprs][beacon]")
{
    Track t;
    t.plan.interval = APRS_BEACON_5M;
    t.fix.valid = false;
    t.drive(600, 50);
    REQUIRE(t.sent.empty());

    t.fix.valid = true;
    t.drive(10, 50);
    REQUIRE(t.sent.size() == 1);
    REQUIRE(t.sent[0].reason == APRS_REASON_FIRST);

    // A tunnel of 20 minutes: one after it, not all that were missed
    t.fix.valid = false;
    t.drive(1200, 50);
    REQUIRE(t.sent.size() == 1);
    t.fix.valid = true;
    t.drive(100, 50);
    REQUIRE(t.sent.size() == 2);
    REQUIRE(t.sent[1].reason == APRS_REASON_TIME);
}

TEST_CASE("The ticks wrap", "[aprs][beacon]")
{
    Track t(UINT32_MAX - (7 * MINUTE));
    t.plan.interval = APRS_BEACON_5M;
    t.plan.decay = true;
    t.drive(1201, 50);
    REQUIRE(t.sent.size() == 5);
    for (size_t i = 0; i < 4; i++)
        REQUIRE(t.gap(i) == 5 * MINUTE);
}

TEST_CASE("A beacon cut off is sent again", "[aprs][beacon]")
{
    Track t;
    t.plan.interval = APRS_BEACON_30M;
    t.plan.decay = true;

    // Before the first there is nothing to repeat
    aprsBeacon_cut(&t.last);
    REQUIRE_FALSE(t.last.cut);
    t.drive(1, 0);
    REQUIRE(t.sent.size() == 1);
    aprsBeacon_cut(&t.last);
    t.drive(120, 0);
    REQUIRE(t.sent.size() == 2);
    REQUIRE(t.sent[1].reason == APRS_REASON_AGAIN);
    REQUIRE(t.gap(0) == APRS_BEACON_MIN_MS);
    // It is the same beacon still
    REQUIRE(t.last.stays == 0);
}

TEST_CASE("Status of the beacons", "[aprs][beacon]")
{
    Track t;
    struct aprsBeaconStatus status;
    aprsBeacon_status(&t.last, &t.plan, &t.fix, t.now, &status);
    REQUIRE(status.hold == APRS_HOLD_OFF);
    REQUIRE_FALSE(status.sent);

    t.plan.interval = APRS_BEACON_10M;
    t.fix.valid = false;
    aprsBeacon_status(&t.last, &t.plan, &t.fix, t.now, &status);
    REQUIRE(status.hold == APRS_HOLD_POSITION);
    REQUIRE(status.due == APRS_REASON_NONE);

    t.fix.valid = true;
    aprsBeacon_status(&t.last, &t.plan, &t.fix, t.now, &status);
    REQUIRE(status.hold == APRS_HOLD_NONE);
    REQUIRE(status.due == APRS_REASON_FIRST);
    REQUIRE(status.waitMs == 0);

    t.drive(1, 0);
    aprsBeacon_status(&t.last, &t.plan, &t.fix, t.now + (4 * MINUTE), &status);
    REQUIRE(status.sent);
    REQUIRE(status.last == APRS_REASON_FIRST);
    REQUIRE(status.ageMs == 4 * MINUTE);
    REQUIRE(status.waitMs == 6 * MINUTE);
    REQUIRE(status.intervalMs == 10 * MINUTE);
    REQUIRE(status.pace == APRS_PACE_SET);

    t.plan.interval = APRS_BEACON_OFF;
    t.plan.move = APRS_MOVE_1KM;
    aprsBeacon_status(&t.last, &t.plan, &t.fix, t.now + MINUTE, &status);
    REQUIRE(status.waitMs == APRS_BEACON_NEVER);
}

static std::string format(const struct aprsBeaconText &text,
                          const struct aprsFix &fix)
{
    char info[APRS_BEACON_INFO_SIZE];
    const size_t length = aprsBeacon_format(&text, &fix, info);
    REQUIRE(length == strlen(info));
    return info;
}

// The position is that of APRS Protocol Reference 1.0.1, chapter 8
TEST_CASE("Text of a beacon", "[aprs][beacon]")
{
    struct aprsBeaconText text = { "/>", "", APRS_DATA_BOTH };
    struct aprsFix fix = {};
    fix.latitude = 49058333;
    fix.longitude = -72029167;
    fix.valid = true;
    static const std::string car = "!4903.50N/07201.75W>";
    REQUIRE(format(text, fix) == car);

    // 36 knots, 1234 feet
    fix.speed = 67;
    fix.course = 88;
    fix.altitude = 376;
    fix.hasAltitude = true;
    REQUIRE(format(text, fix) == car + "088/036/A=001234");
    text.comment = "Test 001234";
    REQUIRE(format(text, fix) == car + "088/036/A=001234Test 001234");
    text.data = APRS_DATA_COURSE;
    REQUIRE(format(text, fix) == car + "088/036Test 001234");
    text.data = APRS_DATA_ALTITUDE;
    REQUIRE(format(text, fix) == car + "/A=001234Test 001234");
    text.data = APRS_DATA_NONE;
    REQUIRE(format(text, fix) == car + "Test 001234");

    text.data = APRS_DATA_BOTH;
    SECTION("the longest comment fits")
    {
        text.comment = "123456789012345678901234567";
        REQUIRE(format(text, fix) == car + "088/036/A=001234" + text.comment);
    }
    SECTION("a two-dimensional fix has no altitude")
    {
        fix.hasAltitude = false;
        text.comment = "";
        REQUIRE(format(text, fix) == car + "088/036");
    }
    SECTION("below the sea neither")
    {
        fix.altitude = -20;
        text.comment = "";
        REQUIRE(format(text, fix) == car + "088/036");
    }
    SECTION("characters kept for other uses")
    {
        fix.course = APRS_BEACON_COURSE_NONE;
        fix.hasAltitude = false;
        text.comment = "a|b~c";
        REQUIRE(format(text, fix) == car + "a b c");
    }
    SECTION("symbols")
    {
        text.data = APRS_DATA_NONE;
        text.comment = "";
        text.symbol = "\\j";
        REQUIRE(format(text, fix) == "!4903.50N\\07201.75Wj");
        text.symbol = "7#";
        REQUIRE(format(text, fix) == "!4903.50N707201.75W#");
        // Erased and unset ones
        text.symbol = "";
        REQUIRE(format(text, fix) == car);
        text.symbol = "a>";
        REQUIRE(format(text, fix) == car);
        text.symbol = "/";
        REQUIRE(format(text, fix) == car);
    }
    SECTION("the weather symbol has the wind there")
    {
        text.symbol = "/_";
        text.comment = "";
        REQUIRE(format(text, fix) == "!4903.50N/07201.75W_/A=001234");
    }
}

TEST_CASE("Position from the GPS", "[aprs][beacon]")
{
    struct aprsFix fix;
    gps_t gps = {};
    settings_t settings = default_settings;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE_FALSE(fix.valid);

    gps.fix_quality = FIX_QUALITY_GPS;
    gps.fix_type = FIX_TYPE_3D;
    gps.latitude = 48100000;
    gps.longitude = 17100000;
    gps.altitude = 152;
    gps.speed = 2;
    gps.tmg_true = 77;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE(fix.valid);
    REQUIRE(fix.hasAltitude);
    REQUIRE(fix.altitude == 152);
    REQUIRE(fix.course == APRS_BEACON_COURSE_NONE);
    gps.speed = 3;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE(fix.course == 77);
    gps.tmg_true = 0;
    gps.fix_type = FIX_TYPE_2D;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE(fix.course == 360);
    REQUIRE_FALSE(fix.hasAltitude);

    // The fixed position only where the user lets it be sent
    gps.fix_quality = FIX_QUALITY_NO_FIX;
    settings.gpsFixed = 1;
    settings.gpsFixedLat = 48000000;
    settings.gpsFixedLon = 17000000;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE_FALSE(fix.valid);
    settings.gpsFixedSend = 1;
    aprsBeacon_fix(&gps, &settings, &fix);
    REQUIRE(fix.valid);
    REQUIRE(fix.latitude == 48000000);
    REQUIRE(fix.course == APRS_BEACON_COURSE_NONE);
    REQUIRE_FALSE(fix.hasAltitude);
}

TEST_CASE("Choosing a symbol", "[aprs][beacon]")
{
    char symbol[3] = "/>";
    REQUIRE(std::string(aprsBeacon_symbolName(symbol)) == "Car");

    int steps = 0;
    do {
        aprsBeacon_symbolStep(symbol, true);
        REQUIRE(aprsBeacon_symbolValid(symbol));
        REQUIRE(aprsBeacon_symbolName(symbol) != nullptr);
        steps++;
    } while (strcmp(symbol, "/>") != 0);
    REQUIRE(steps > 20);
    aprsBeacon_symbolStep(symbol, false);
    aprsBeacon_symbolStep(symbol, true);
    REQUIRE(std::string(symbol) == "/>");

    // Every table: / 0-9 A-Z and the backslash
    steps = 0;
    do {
        aprsBeacon_symbolTurn(symbol, false);
        REQUIRE(aprsBeacon_symbolValid(symbol));
        steps++;
    } while (symbol[0] != '/');
    REQUIRE(steps == 38);
    steps = 0;
    do {
        aprsBeacon_symbolTurn(symbol, true);
        REQUIRE(aprsBeacon_symbolValid(symbol));
        steps++;
    } while (symbol[1] != '>');
    REQUIRE(steps == 94);

    strcpy(symbol, "7#");
    REQUIRE(aprsBeacon_symbolName(symbol) == nullptr);
    aprsBeacon_symbolStep(symbol, false);
    REQUIRE(std::string(symbol) == "/>");
}

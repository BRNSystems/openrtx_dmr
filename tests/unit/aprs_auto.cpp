/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

#include "core/aprs_auto.h"
#include "core/settings.h"

static constexpr uint32_t MINUTE = 60000;

/**
 * An APRS mode without a radio: time passes in looks at the channel.
 */
struct Station {
    struct aprsAuto state = {};
    struct aprsAutoWant want = {};
    uint32_t now = 1000;
    bool quiet = true;

    Station()
    {
        want.text.symbol = "/>";
        want.text.comment = "";
        aprsAuto_enter(&state, now);
    }

    /// Wait at most ms for something to send; it counts as sent.
    enum aprsAutoTask wait(const uint32_t ms)
    {
        const uint32_t start = now;
        while ((now - start) < ms) {
            now += APRS_AUTO_LOOK_MS;
            const enum aprsAutoTask task = aprsAuto_next(&state, &want, quiet,
                                                         now);
            if (task != APRS_AUTO_NONE)
                return task;
        }
        return APRS_AUTO_NONE;
    }

    std::string send(const enum aprsAutoTask task)
    {
        char info[APRS_AUTO_INFO_SIZE] = {};
        const size_t length = aprsAuto_format(&state, task, &want, info);
        REQUIRE(length == strlen(info));
        aprsAuto_sent(&state, task, &want, now);
        return info;
    }

    bool message(const char *from, const char *text)
    {
        return aprsAuto_message(&state, from, (const uint8_t *)text,
                                strlen(text), now);
    }
};

TEST_CASE("APRS sends nothing by itself unless told", "[aprs][auto]")
{
    Station s;
    s.want.fix.valid = true;
    REQUIRE_FALSE(s.message("KB2ICI-14", ":WU2Z     :Testing{003"));
    REQUIRE(s.wait(70 * MINUTE) == APRS_AUTO_NONE);
}

// The examples of APRS Protocol Reference 1.0.1, chapter 14
TEST_CASE("A message with a number is acknowledged", "[aprs][auto]")
{
    Station s;
    s.want.ack = true;

    REQUIRE_FALSE(s.message("KB2ICI-14", ":WU2Z     :Testing{003"));
    REQUIRE(s.wait(1000) == APRS_AUTO_ACK);
    REQUIRE(s.send(APRS_AUTO_ACK) == ":KB2ICI-14:ack003");
    REQUIRE(s.wait(MINUTE) == APRS_AUTO_NONE);
}

TEST_CASE("A message without a number is not acknowledged", "[aprs][auto]")
{
    Station s;
    s.want.ack = true;

    REQUIRE_FALSE(s.message("KB2ICI-14", ":WU2Z     :Testing"));
    REQUIRE_FALSE(s.message("KB2ICI-14", ":WU2Z     :Testing"));
    REQUIRE_FALSE(s.message("KB2ICI-14", ":WU2Z     :Testing{"));
    REQUIRE(s.wait(MINUTE) == APRS_AUTO_NONE);
}

TEST_CASE("A repeated message is acknowledged again after 30 s", "[aprs][auto]")
{
    static const char text[] = ":WU2Z     :Testing{12345";
    Station s;
    s.want.ack = true;

    REQUIRE_FALSE(s.message("N0CALL", text));
    REQUIRE(s.wait(1000) == APRS_AUTO_ACK);
    REQUIRE(s.send(APRS_AUTO_ACK) == ":N0CALL   :ack12345");

    s.now += 10000;
    REQUIRE(s.message("N0CALL", text));
    REQUIRE(s.wait(1000) == APRS_AUTO_NONE);
    s.now += 25000;
    REQUIRE(s.message("N0CALL", text));
    REQUIRE(s.wait(1000) == APRS_AUTO_ACK);
    s.send(APRS_AUTO_ACK);

    // The same text from another station is another message
    REQUIRE_FALSE(s.message("N0CALL-1", text));
    REQUIRE(s.wait(1000) == APRS_AUTO_ACK);
}

TEST_CASE("An acknowledgement waits for a quiet channel, not for long",
          "[aprs][auto]")
{
    Station s;
    s.want.ack = true;
    s.quiet = false;

    s.message("N0CALL", ":WU2Z     :Testing{1");
    REQUIRE(s.wait(5000) == APRS_AUTO_NONE);
    SECTION("sent when quiet")
    {
        s.quiet = true;
        REQUIRE(s.wait(1000) == APRS_AUTO_ACK);
    }
    SECTION("given up")
    {
        REQUIRE(s.wait(APRS_AUTO_ACK_KEEP_MS) == APRS_AUTO_NONE);
        s.quiet = true;
        REQUIRE(s.wait(MINUTE) == APRS_AUTO_NONE);
    }
}

TEST_CASE("Beacons by time", "[aprs][auto]")
{
    Station s;
    s.want.plan.interval = APRS_BEACON_5M;
    s.want.fix.latitude = 49058333;
    s.want.fix.longitude = -72029167;

    // No fix, no beacon
    REQUIRE(s.wait(20 * MINUTE) == APRS_AUTO_NONE);
    s.want.fix.valid = true;
    REQUIRE(s.wait(1000) == APRS_AUTO_BEACON);
    REQUIRE(s.send(APRS_AUTO_BEACON) == "!4903.50N/07201.75W>");
    const uint32_t first = s.now;
    REQUIRE(s.wait(4 * MINUTE) == APRS_AUTO_NONE);

    // Leaving the mode and coming back does not send one more
    aprsAuto_enter(&s.state, s.now);
    REQUIRE(s.wait(2 * MINUTE) == APRS_AUTO_BEACON);
    REQUIRE((s.now - first) >= 5 * MINUTE);
    REQUIRE((s.now - first) <= 5 * MINUTE + 1000);
}

TEST_CASE("No beacon just after the mode was entered", "[aprs][auto]")
{
    Station s;
    s.want.plan.interval = APRS_BEACON_1M;
    s.want.fix.valid = true;

    REQUIRE(s.wait(APRS_AUTO_SETTLE_MS - 1000) == APRS_AUTO_NONE);
    REQUIRE(s.wait(2000) == APRS_AUTO_BEACON);
}

TEST_CASE("Beacons by movement", "[aprs][auto]")
{
    Station s;
    s.want.plan.move = APRS_MOVE_1KM;
    s.want.fix.valid = true;
    s.want.fix.latitude = 50000000;
    REQUIRE(s.wait(MINUTE) == APRS_AUTO_BEACON);
    s.send(APRS_AUTO_BEACON);

    // A degree of latitude is 111.2 km: 890 m, then 1112 m
    s.want.fix.latitude = 50008000;
    REQUIRE(s.wait(60 * MINUTE) == APRS_AUTO_NONE);
    s.want.fix.latitude = 50010000;
    REQUIRE(s.wait(1000) == APRS_AUTO_BEACON);
    s.send(APRS_AUTO_BEACON);

    // At most every 30 s
    s.want.fix.latitude = 50030000;
    REQUIRE(s.wait(APRS_BEACON_MIN_MS - 1000) == APRS_AUTO_NONE);
    REQUIRE(s.wait(2000) == APRS_AUTO_BEACON);
}

TEST_CASE("The SOS beacon repeats until ended", "[aprs][auto]")
{
    Station s;
    s.want.sos = true;

    REQUIRE(s.wait(1000) == APRS_AUTO_SOS);
    REQUIRE(s.send(APRS_AUTO_SOS) == ">!EMERGENCY! SOS, no position");

    s.want.fix.valid = true;
    s.want.fix.latitude = 49058333;
    s.want.fix.longitude = -72029167;
    REQUIRE(s.wait(APRS_AUTO_SOS_MS - 1000) == APRS_AUTO_NONE);
    REQUIRE(s.wait(2000) == APRS_AUTO_SOS);
    REQUIRE(s.send(APRS_AUTO_SOS) == "!4903.50N\\07201.75W!!EMERGENCY! SOS");

    // A busy channel holds it for 10 s only
    s.quiet = false;
    REQUIRE(s.wait(APRS_AUTO_SOS_MS + APRS_AUTO_SOS_WAIT_MS - 1000)
            == APRS_AUTO_NONE);
    REQUIRE(s.wait(2000) == APRS_AUTO_SOS);
    s.send(APRS_AUTO_SOS);

    s.quiet = true;
    s.want.sos = false;
    REQUIRE(s.wait(10 * MINUTE) == APRS_AUTO_NONE);
}

TEST_CASE("Path of the automatic frames", "[aprs][auto]")
{
    struct ax25_path path;

    aprsAuto_path(APRS_PATH_NONE, &path);
    REQUIRE(path.length == 0);
    aprsAuto_path(APRS_PATH_WIDE2, &path);
    REQUIRE(path.length == 2);
    REQUIRE(std::string(path.address[0].callsign) == "WIDE1");
    REQUIRE(path.address[0].ssid == 1);
    REQUIRE(std::string(path.address[1].callsign) == "WIDE2");
    REQUIRE_FALSE(path.address[1].repeated);
    aprsAuto_path(APRS_PATH_NUM, &path);
    REQUIRE(path.length == 0);
}

TEST_CASE("On the frequency for other modes only a beacon is sent",
          "[aprs][auto]")
{
    Station s;
    s.want.away = true;
    s.want.ack = true;
    s.want.sos = true;
    s.want.fix.valid = true;
    s.message("KB2ICI-14", ":WU2Z     :Testing{003");
    REQUIRE(s.wait(20000) == APRS_AUTO_NONE);

    // It is due, and does not wait for the mode to settle
    s.want.plan.interval = APRS_BEACON_5M;
    aprsAuto_enter(&s.state, s.now);
    s.quiet = false;
    REQUIRE(s.wait(3000) == APRS_AUTO_NONE);
    s.quiet = true;
    REQUIRE(s.wait(2 * APRS_AUTO_LOOK_MS) == APRS_AUTO_BEACON);
    s.send(APRS_AUTO_BEACON);
    REQUIRE(s.state.beacon.reason == APRS_REASON_FIRST);
    REQUIRE(s.wait(MINUTE) == APRS_AUTO_NONE);
}

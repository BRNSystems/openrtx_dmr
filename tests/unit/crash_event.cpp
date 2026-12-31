/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <string>

#include "core/crash_event.h"

static std::string party(const char *text)
{
    return std::string(text, strnlen(text, EVENTLOG_PARTY_LEN));
}

TEST_CASE("Crash report becomes an event", "[eventlog][crash]")
{
    struct eventRecord rec;

    REQUIRE(crashEvent_fill("reset: pin software\n\r\n***Unexpected HardFault"
                            " @ 0x0801a2b4\r\nFault escalation occurred\r\n",
                            &rec));
    REQUIRE(rec.kind == EVENT_CRASH);
    REQUIRE(rec.frequency == 0);
    REQUIRE(party(rec.src) == "HARDFAULT");
    REQUIRE(party(rec.dst) == "0801a2b4");

    REQUIRE(
        crashEvent_fill("reset: software\n\r\n***Stack overflow\r\n", &rec));
    REQUIRE(party(rec.src) == "STACK");
    REQUIRE(rec.dst[0] == '\0');

    // A new text of the kernel, one cut off, a reset without a text
    REQUIRE(crashEvent_fill("reset: software\n***Something else @ 0x08", &rec));
    REQUIRE(party(rec.src) == "ERROR");
    REQUIRE(rec.dst[0] == '\0');
    REQUIRE(crashEvent_fill("reset: pin independent watchdog\n"
                            "no error recorded",
                            &rec));
    REQUIRE(party(rec.src) == "WATCHDOG");
}

TEST_CASE("A normal start is no event", "[eventlog][crash]")
{
    struct eventRecord rec = {};

    for (const char *report : { "",
                                "reset: brown-out pin power-on\n"
                                "no error recorded",
                                "reset: pin software\nno error recorded" })
        REQUIRE_FALSE(crashEvent_fill(report, &rec));
    REQUIRE(rec.kind == 0);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/settings_help.h"
#include "core/settings_table.h"
#include "core/text_wrap.h"

static constexpr size_t MAX_LINES = 16;

// Every character one unit wide, so the width counts characters
static uint16_t unitWidth(const char c)
{
    (void)c;
    return 1;
}

static bool lineIs(const struct textLine &line, const char *text)
{
    return (line.len == strlen(text))
        && (strncmp(line.start, text, line.len) == 0);
}

TEST_CASE("Text wrap breaks at spaces and newlines", "[help][wrap]")
{
    struct textLine lines[MAX_LINES];

    SECTION("Short text is one line")
    {
        REQUIRE(text_wrap("Hello", 10, unitWidth, lines, MAX_LINES) == 1);
        REQUIRE(lineIs(lines[0], "Hello"));
    }

    SECTION("Breaks at the last space that fits, drops the spaces")
    {
        const char *text = "one two three four";
        REQUIRE(text_wrap(text, 9, unitWidth, lines, MAX_LINES) == 3);
        REQUIRE(lineIs(lines[0], "one two"));
        REQUIRE(lineIs(lines[1], "three"));
        REQUIRE(lineIs(lines[2], "four"));
    }

    SECTION("A space at the edge")
    {
        REQUIRE(text_wrap("abc def", 3, unitWidth, lines, MAX_LINES) == 2);
        REQUIRE(lineIs(lines[0], "abc"));
        REQUIRE(lineIs(lines[1], "def"));
    }

    SECTION("Newlines break and keep empty lines")
    {
        REQUIRE(text_wrap("a\n\nb", 10, unitWidth, lines, MAX_LINES) == 3);
        REQUIRE(lineIs(lines[0], "a"));
        REQUIRE(lineIs(lines[1], ""));
        REQUIRE(lineIs(lines[2], "b"));
    }

    SECTION("A word longer than a line is split")
    {
        REQUIRE(text_wrap("abcdefg", 3, unitWidth, lines, MAX_LINES) == 3);
        REQUIRE(lineIs(lines[0], "abc"));
        REQUIRE(lineIs(lines[2], "g"));
    }

    SECTION("Counts all lines, stores at most max")
    {
        REQUIRE(text_wrap("a b c d", 1, unitWidth, lines, 2) == 4);
        REQUIRE(lineIs(lines[1], "b"));
        REQUIRE(text_wrap("a b", 1, unitWidth, nullptr, 0) == 2);
    }

    SECTION("Empty text has no lines")
    {
        REQUIRE(text_wrap("", 10, unitWidth, lines, MAX_LINES) == 0);
    }
}

TEST_CASE("Help of a menu entry", "[help][settings]")
{
    SECTION("Finds by menu and label, ignoring case")
    {
        REQUIRE(settings_helpFind("Display", "Brightness")
                == SETTING_BRIGHTNESS);
        REQUIRE(settings_helpFind("display", "battery icon")
                == SETTING_BATTERY_ICON);
        REQUIRE(settings_helpFind(nullptr, "Timer") == SETTING_DISPLAY_TIMER);
    }

    SECTION("Takes the section of the menu")
    {
        REQUIRE(settings_helpFind("Dual watch", "DW mode")
                == SETTING_DUAL_MODE);
        REQUIRE(settings_helpFind("Scan", "DW mode") == -ENOENT);
    }

    SECTION("Unknown entries have none")
    {
        REQUIRE(settings_helpFind("Display", "Nothing") == -ENOENT);
        REQUIRE(settings_helpFind("Display", "Bright") == -ENOENT);
        REQUIRE(settings_helpFind("Display", "Settings") == -ENOENT);
    }
}

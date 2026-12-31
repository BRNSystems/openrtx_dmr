/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <sstream>
#include <string>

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

extern "C" {
// tests/unit/help_source.c and help_source_plus.c
size_t source_help(const uint16_t id, const enum settingHelpPart part,
                   char *buf, const size_t size);
const char *source_plain(const uint16_t id, const int part);
size_t plus_help(const uint16_t id, const enum settingHelpPart part, char *buf,
                 const size_t size);
const char *plus_plain(const uint16_t id, const int part);
}

using help_t = decltype(&settings_help);
using plain_t = decltype(&source_plain);

/*
 * Every part of every setting unpacks to the text of the table.
 */
static void checkUnpacked(help_t unpack, plain_t plain)
{
    static const enum settingHelpPart parts[] = {
        HELP_WHERE,
        HELP_TEXT,
        HELP_CHOICES,
    };

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        for (const enum settingHelpPart part : parts) {
            const char *text = plain(id, part);
            const std::string want = (text != nullptr) ? text : "";
            const size_t room = (part == HELP_WHERE) ? HELP_LABEL_SIZE
                                                     : HELP_SIZE;
            char buf[HELP_SIZE];
            INFO(settings_info(id)->name << " part " << part);
            REQUIRE(unpack(id, part, buf, sizeof(buf)) == want.size());
            REQUIRE(want == buf);
            REQUIRE(want.size() < room);
            REQUIRE(unpack(id, part, nullptr, 0) == want.size());

            char cut[6] = "#####";
            REQUIRE(unpack(id, part, cut, 5) == want.size());
            REQUIRE(want.substr(0, 4) == cut);
            REQUIRE(cut[5] == '\0');
        }
    }
}

TEST_CASE("The packed help is the help of the table", "[help][settings]")
{
    checkUnpacked(settings_help, source_plain);
    checkUnpacked(source_help, source_plain);
    checkUnpacked(plus_help, plus_plain);

    // The variants differ, or the Plus one was not tested
    CHECK(strcmp(source_plain(SETTING_TX_POWER_LEVEL, HELP_CHOICES),
                 plus_plain(SETTING_TX_POWER_LEVEL, HELP_CHOICES)) != 0);
}

TEST_CASE("Labels and names of values of the packed help", "[help][settings]")
{
    char buf[HELP_SIZE];

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        INFO(settings_info(id)->name);

        const char *where = source_plain(id, HELP_WHERE);
        std::string label = settings_info(id)->name;
        if (where != nullptr) {
            label = where;
            const size_t at = label.rfind("> ");
            if (at != std::string::npos)
                label = label.substr(at + 2);
        }
        settings_helpLabel(id, buf, sizeof(buf));
        REQUIRE(label == buf);

        const char *choices = source_plain(id, HELP_CHOICES);
        int64_t count = 0;
        if (choices != nullptr) {
            std::stringstream names(choices);
            std::string name;
            while (std::getline(names, name, '|')) {
                REQUIRE(settings_helpChoice(id, count++, buf, sizeof(buf)));
                REQUIRE(name == buf);
                // Cut to the buffer
                REQUIRE(settings_helpChoice(id, count - 1, buf, 3));
                REQUIRE(name.substr(0, 2) == buf);
            }
        }
        REQUIRE(settings_helpChoice(id, count, buf, sizeof(buf)) == false);
        REQUIRE(settings_helpChoice(id, count + 40, buf, sizeof(buf)) == false);
    }
}

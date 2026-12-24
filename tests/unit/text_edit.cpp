/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/text_edit.h"

static constexpr uint32_t TIMEOUT_MS = 1000;

static void start(struct textEdit *te, char *buf, const char *text,
                  const size_t cap)
{
    const size_t len = strlen(text);
    memcpy(buf, text, len);
    textedit_init(te, buf, len, cap);
}

TEST_CASE("Text edit insert and delete at the cursor", "[textedit]")
{
    char buf[16];
    struct textEdit te;

    start(&te, buf, "ac", 15);
    REQUIRE_FALSE(te.dirty);
    textedit_move(&te, true);
    REQUIRE(textedit_insert(&te, 'b') == 0);
    REQUIRE(strcmp(buf, "abc") == 0);
    REQUIRE(te.cursor == 2);
    REQUIRE(te.dirty);

    textedit_backspace(&te);
    REQUIRE(strcmp(buf, "ac") == 0);
    REQUIRE(te.cursor == 1);

    textedit_move(&te, false);
    textedit_backspace(&te); // at the start: nothing
    REQUIRE(strcmp(buf, "ac") == 0);
    textedit_move(&te, false);
    REQUIRE(te.cursor == 0);
}

TEST_CASE("Text edit full", "[textedit]")
{
    char buf[4];
    struct textEdit te;

    start(&te, buf, "abc", 3);
    REQUIRE(textedit_insert(&te, 'd') == -ENOSPC);
    REQUIRE(textedit_tap(&te, 2, "abc", 0, TIMEOUT_MS) == -ENOSPC);
    REQUIRE(strcmp(buf, "abc") == 0);
}

TEST_CASE("Text edit multi-tap", "[textedit]")
{
    char buf[16];
    struct textEdit te;

    start(&te, buf, "", 15);
    REQUIRE(textedit_tap(&te, 2, "abc", 0, TIMEOUT_MS) == 0);
    REQUIRE(textedit_tap(&te, 2, "abc", 100, TIMEOUT_MS) == 0);
    REQUIRE(strcmp(buf, "b") == 0);
    REQUIRE(textedit_tap(&te, 2, "abc", 200, TIMEOUT_MS) == 0);
    REQUIRE(textedit_tap(&te, 2, "abc", 300, TIMEOUT_MS) == 0);
    REQUIRE(strcmp(buf, "a") == 0); // wrapped around

    SECTION("Timeout starts a new character")
    {
        textedit_tap(&te, 2, "abc", 2000, TIMEOUT_MS);
        REQUIRE(strcmp(buf, "aa") == 0);
    }
    SECTION("Another key starts a new character")
    {
        textedit_tap(&te, 3, "def", 400, TIMEOUT_MS);
        REQUIRE(strcmp(buf, "ad") == 0);
    }
    SECTION("A move ends the character")
    {
        textedit_move(&te, false);
        textedit_tap(&te, 2, "abc", 400, TIMEOUT_MS);
        REQUIRE(strcmp(buf, "aa") == 0);
        REQUIRE(te.cursor == 1);
    }
}

TEST_CASE("Text edit line moves", "[textedit]")
{
    char buf[32];
    struct textEdit te;

    start(&te, buf, "hello\nab\nworld", 31);
    te.cursor = 4;            // "hell|o"
    textedit_moveLine(&te, true);
    REQUIRE(te.cursor == 8);  // end of the short line "ab"
    textedit_moveLine(&te, true);
    REQUIRE(te.cursor == 11); // "wo|rld", column 2
    textedit_moveLine(&te, true);
    REQUIRE(te.cursor == te.len);
    textedit_moveLine(&te, false);
    REQUIRE(te.cursor == 8);
    textedit_moveLine(&te, false);
    REQUIRE(te.cursor == 2);
    textedit_moveLine(&te, false);
    REQUIRE(te.cursor == 0);
    REQUIRE(textedit_lineStart(&te, 10) == 9);
}

/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "core/fs.h"
#include "core/m17_dest.h"
#include "interfaces/nvmem.h"

static constexpr char BOOK_TEXT[] = "R M17-USA A\n"
                                    "S AB1CDE\n"
                                    "R m17-de b\r\n"
                                    "# a comment\n"
                                    "R M17-TOOLONG A\n"
                                    "R M17-XYZ\n"
                                    "S BAD CALL\n"
                                    "S N0CALL";

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/m17_dest_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

TEST_CASE("M17 destinations: add, find, remove", "[m17][dest]")
{
    struct m17DestBook book;
    m17dest_clear(&book);

    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "m17-usa", 'a') == 0);
    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "M17-USA", 'B') == 0);
    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "M17-USA", 'A') == -EEXIST);
    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "ab1cde", 'X') == 0);
    REQUIRE(book.entry[M17_DEST_STATIONS][0].module == '\0');
    REQUIRE(strcmp(book.entry[M17_DEST_REFLECTORS][0].call, "M17-USA") == 0);

    REQUIRE(m17dest_find(&book, M17_DEST_REFLECTORS, "M17-USA", 'B') == 1);
    REQUIRE(m17dest_find(&book, M17_DEST_STATIONS, "AB1CDE", 0) == 0);
    REQUIRE(m17dest_find(&book, M17_DEST_STATIONS, "N0CALL", 0) == -ENOENT);

    REQUIRE(m17dest_remove(&book, M17_DEST_REFLECTORS, 0) == 0);
    REQUIRE(book.count[M17_DEST_REFLECTORS] == 1);
    REQUIRE(book.entry[M17_DEST_REFLECTORS][0].module == 'B');
    REQUIRE(m17dest_remove(&book, M17_DEST_REFLECTORS, 1) == -ENOENT);
    REQUIRE(m17dest_remove(&book, M17_DEST_LISTS, 0) == -EINVAL);
}

TEST_CASE("M17 destinations refuse bad entries", "[m17][dest]")
{
    struct m17DestBook book;
    m17dest_clear(&book);

    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "", 0) == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "TENCHARSXX", 0) == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "AB CD", 0) == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "AB#1", 0) == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "M17-ABCDE", 'A')
            == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "M17-USA", '1') == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_LISTS, "M17-USA", 'A') == -EINVAL);
    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "123456789", 0) == 0);
}

TEST_CASE("M17 destinations: a list holds M17_DEST_MAX", "[m17][dest]")
{
    struct m17DestBook book;
    m17dest_clear(&book);

    for (int i = 0; i < M17_DEST_MAX; i++) {
        char call[8];
        snprintf(call, sizeof(call), "AB%d", i);
        REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, call, 0) == 0);
    }

    REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, "N0CALL", 0) == -ENOSPC);
    REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, "M17-USA", 'A') == 0);
}

TEST_CASE("M17 destination field text", "[m17][dest]")
{
    struct m17Dest station = { "AB1CDE", '\0' };
    struct m17Dest short_ = { "M17-DE", 'B' };
    struct m17Dest full = { "M17-ABCD", 'Z' };
    char text[M17_DEST_CALL_SIZE];

    m17dest_text(&station, text);
    REQUIRE(strcmp(text, "AB1CDE") == 0);
    m17dest_text(&short_, text);
    REQUIRE(strcmp(text, "M17-DE  B") == 0);
    m17dest_text(&full, text);
    REQUIRE(strcmp(text, "M17-ABCDZ") == 0);

    REQUIRE(m17dest_commandText(M17_CMD_LINK, &short_, text) == 0);
    REQUIRE(strcmp(text, "M17-DE  B") == 0);
    REQUIRE(m17dest_commandText(M17_CMD_UNLINK, nullptr, text) == 0);
    REQUIRE(strcmp(text, "UNLINK") == 0);
    REQUIRE(m17dest_commandText(M17_CMD_INFO, nullptr, text) == 0);
    REQUIRE(strcmp(text, "INFO") == 0);
    REQUIRE(m17dest_commandText(M17_CMD_ECHO, nullptr, text) == 0);
    REQUIRE(strcmp(text, "ECHO") == 0);
    REQUIRE(m17dest_commandText(M17_CMD_LINK, &station, text) == -EINVAL);
    REQUIRE(m17dest_commandText(M17_CMD_LINK, nullptr, text) == -EINVAL);
    REQUIRE(m17dest_commandText(M17_CMD_COUNT, nullptr, text) == -EINVAL);
}

TEST_CASE("M17 destination file text: parse and format", "[m17][dest]")
{
    struct m17DestBook book;
    m17dest_parse(&book, BOOK_TEXT, strlen(BOOK_TEXT));

    REQUIRE(book.count[M17_DEST_REFLECTORS] == 2);
    REQUIRE(book.count[M17_DEST_STATIONS] == 2);
    REQUIRE(m17dest_find(&book, M17_DEST_REFLECTORS, "M17-USA", 'A') == 0);
    REQUIRE(m17dest_find(&book, M17_DEST_REFLECTORS, "M17-DE", 'B') == 1);
    REQUIRE(m17dest_find(&book, M17_DEST_STATIONS, "AB1CDE", 0) == 0);
    REQUIRE(m17dest_find(&book, M17_DEST_STATIONS, "N0CALL", 0) == 1);

    char text[M17_DEST_FILE_MAX];
    size_t len = m17dest_format(&book, text, sizeof(text));
    const char expected[] = "R M17-USA A\nR M17-DE B\nS AB1CDE\nS N0CALL\n";
    REQUIRE(len == strlen(expected));
    REQUIRE(memcmp(text, expected, len) == 0);

    // Too small a buffer: whole lines only
    len = m17dest_format(&book, text, 15);
    REQUIRE(len == strlen("R M17-USA A\n"));
}

TEST_CASE("M17 destinations: full book fits the file size", "[m17][dest]")
{
    struct m17DestBook book;
    m17dest_clear(&book);

    for (int i = 0; i < M17_DEST_MAX; i++) {
        char call[M17_DEST_CALL_SIZE];
        snprintf(call, sizeof(call), "M17-AB%02d", i);
        REQUIRE(m17dest_add(&book, M17_DEST_REFLECTORS, call, 'Z') == 0);
        snprintf(call, sizeof(call), "ABCDEF%03d", i);
        REQUIRE(m17dest_add(&book, M17_DEST_STATIONS, call, 0) == 0);
    }

    char text[M17_DEST_FILE_MAX];
    const size_t len = m17dest_format(&book, text, sizeof(text));
    struct m17DestBook back;
    m17dest_parse(&back, text, len);
    REQUIRE(memcmp(&back, &book, sizeof(book)) == 0);
}

TEST_CASE("M17 destinations: load and save on the file system", "[m17][dest]")
{
    struct m17DestBook book;
    struct m17DestBook back;

    freshVolume();

    // No file yet: an empty book
    REQUIRE(m17dest_load(&back) == 0);
    REQUIRE(back.count[M17_DEST_REFLECTORS] == 0);
    REQUIRE(back.count[M17_DEST_STATIONS] == 0);

    m17dest_parse(&book, BOOK_TEXT, strlen(BOOK_TEXT));
    REQUIRE(m17dest_save(&book) == 0);
    REQUIRE(m17dest_load(&back) == 0);
    REQUIRE(memcmp(&back, &book, sizeof(book)) == 0);

    // Saved again over the old one, shorter
    REQUIRE(m17dest_remove(&book, M17_DEST_STATIONS, 0) == 0);
    REQUIRE(m17dest_save(&book) == 0);
    REQUIRE(m17dest_load(&back) == 0);
    REQUIRE(back.count[M17_DEST_STATIONS] == 1);
    REQUIRE(memcmp(&back, &book, sizeof(book)) == 0);

    // Without a volume
    REQUIRE(fs_unmount() == 0);
    REQUIRE(m17dest_load(&back) < 0);
    REQUIRE(back.count[M17_DEST_STATIONS] == 0);
    REQUIRE(m17dest_save(&book) < 0);
}

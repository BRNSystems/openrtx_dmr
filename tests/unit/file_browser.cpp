/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/file_browser.h"
#include "core/fs.h"
#include "interfaces/nvmem.h"

static constexpr uint16_t DIR_ENTRIES = 23; ///< Over several pages.
static constexpr uint8_t PAGE_ROWS = 5;

/*
 * A fresh, formatted volume on the Linux NVM backend, in a directory of its
 * own, never the emulator's.
 */
static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/fbrowser_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void writeFile(const char *path, const char *text)
{
    struct fsFile *f;
    const size_t len = strlen(text);

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text, len) == (int)len);
    REQUIRE(fs_close(f) == 0);
}

/*
 * A page of a fake screen: lines of a fixed number of characters, wrapped
 * at the column and at newlines.
 */
struct fakePage {
    size_t columns;
    size_t lines;
};

static bool fakeFits(const char *text, size_t count, void *arg)
{
    const struct fakePage *page = static_cast<const struct fakePage *>(arg);
    size_t lines = 1;
    size_t column = 0;

    for (size_t i = 0; i < count; i++) {
        if (text[i] == '\n') {
            lines++;
            column = 0;
        } else if (++column > page->columns) {
            lines++;
            column = 1;
        }
    }

    return lines <= page->lines;
}

TEST_CASE("File browser lists a directory a page at a time", "[fs][fbrowser]")
{
    struct fsInfo rows[PAGE_ROWS];
    char path[32];

    freshVolume();
    REQUIRE(fs_mkdir("/d") == 0);
    for (uint16_t i = 0; i < DIR_ENTRIES; i++) {
        snprintf(path, sizeof(path), "/d/f%02u", (unsigned)i);
        writeFile(path, "x");
    }

    REQUIRE(fbrowser_count("/d") == DIR_ENTRIES);
    REQUIRE(fbrowser_count("/") == 1);
    REQUIRE(fbrowser_count("/missing") == -ENOENT);

    // Every entry exactly once, in the order of the directory
    uint16_t seen = 0;
    for (uint16_t first = 0; first < DIR_ENTRIES; first += PAGE_ROWS) {
        const int n = fbrowser_readPage("/d", first, rows, PAGE_ROWS);
        const uint16_t left = DIR_ENTRIES - first;
        REQUIRE(n == ((left < PAGE_ROWS) ? left : PAGE_ROWS));
        for (int i = 0; i < n; i++) {
            snprintf(path, sizeof(path), "f%02u", (unsigned)(first + i));
            REQUIRE(strcmp(rows[i].name, path) == 0);
            REQUIRE(rows[i].type == FS_TYPE_FILE);
            REQUIRE(rows[i].size == 1);
            seen++;
        }
    }
    REQUIRE(seen == DIR_ENTRIES);

    REQUIRE(fbrowser_readPage("/d", DIR_ENTRIES, rows, PAGE_ROWS) == 0);
    REQUIRE(fbrowser_readPage("/", 0, rows, PAGE_ROWS) == 1);
    REQUIRE(rows[0].type == FS_TYPE_DIR);

    SECTION("Nothing left open")
    {
        REQUIRE(fs_unmount() == 0);
        REQUIRE(fbrowser_count("/d") == -ENODEV);
        REQUIRE(fs_mount() == 0);
    }
}

TEST_CASE("File browser page of the selection", "[fbrowser]")
{
    REQUIRE(fbrowser_pageFirst(0, PAGE_ROWS) == 0);
    REQUIRE(fbrowser_pageFirst(4, PAGE_ROWS) == 0);
    REQUIRE(fbrowser_pageFirst(5, PAGE_ROWS) == 5);
    REQUIRE(fbrowser_pageFirst(22, PAGE_ROWS) == 20);
    REQUIRE(fbrowser_pageFirst(7, 1) == 7);
}

TEST_CASE("File browser sizes and errors as text", "[fbrowser]")
{
    char buf[FBROWSER_ERROR_TEXT];

    fbrowser_sizeText(buf, 0);
    REQUIRE(strcmp(buf, "0 B") == 0);
    fbrowser_sizeText(buf, 1023);
    REQUIRE(strcmp(buf, "1023 B") == 0);
    fbrowser_sizeText(buf, 1024);
    REQUIRE(strcmp(buf, "1.0 KB") == 0);
    fbrowser_sizeText(buf, 1536);
    REQUIRE(strcmp(buf, "1.5 KB") == 0);
    fbrowser_sizeText(buf, 12 * 1024 + 900);
    REQUIRE(strcmp(buf, "12 KB") == 0);
    fbrowser_sizeText(buf, 1024 * 1024 - 1);
    REQUIRE(strcmp(buf, "1023 KB") == 0);
    fbrowser_sizeText(buf, 2 * 1024 * 1024 - 1);
    REQUIRE(strcmp(buf, "1.9 MB") == 0);
    fbrowser_sizeText(buf, 16 * 1024 * 1024);
    REQUIRE(strcmp(buf, "16 MB") == 0);
    fbrowser_sizeText(buf, UINT32_MAX);
    REQUIRE(strcmp(buf, "4095 MB") == 0);

    fbrowser_errorText(buf, -ENOTEMPTY);
    REQUIRE(strcmp(buf, "Not empty") == 0);
    fbrowser_errorText(buf, -ENAMETOOLONG);
    REQUIRE(strcmp(buf, "Name too long") == 0);
    fbrowser_errorText(buf, -ENODEV);
    REQUIRE(strcmp(buf, "No file system") == 0);
    fbrowser_errorText(buf, -EPERM);
    REQUIRE(strcmp(buf, "Error -1") == 0);
}

TEST_CASE("File browser free space and rename", "[fs][fbrowser]")
{
    uint32_t before;
    uint32_t after;
    struct fsInfo info;
    static char big[8192];

    freshVolume();
    REQUIRE(fbrowser_freeBytes(&before) == 0);
    REQUIRE(before > 0);
    REQUIRE((before % 4096) == 0);
    memset(big, 'a', sizeof(big) - 1);
    writeFile("/big", big);
    REQUIRE(fbrowser_freeBytes(&after) == 0);
    REQUIRE(after < before);

    writeFile("/a.txt", "a");
    writeFile("/b.txt", "bb");
    REQUIRE(fbrowser_rename("/a.txt", "/b.txt") == -EEXIST);
    REQUIRE(fs_stat("/b.txt", &info) == 0);
    REQUIRE(info.size == 2);
    REQUIRE(fbrowser_rename("/a.txt", "/c.txt") == 0);
    REQUIRE(fs_stat("/a.txt", &info) == -ENOENT);
    REQUIRE(fs_stat("/c.txt", &info) == 0);
    REQUIRE(fbrowser_rename("/c.txt", "/..") == -EINVAL);
    REQUIRE(fbrowser_rename("/c.txt", "/") == -EINVAL);
    REQUIRE(fbrowser_rename("/missing", "/d.txt") == -ENOENT);
}

TEST_CASE("File browser text is made printable", "[fbrowser]")
{
    char text[] = "a\r\n\tb\x01\x7f\xff~";
    const size_t len = sizeof(text) - 1;

    fbrowser_sanitize(text, len);
    REQUIRE(strlen(text) == len);
    REQUIRE(strcmp(text, "a \n b...~") == 0);

    REQUIRE(fbrowser_skipLine("abc\ndef", 7) == 4);
    REQUIRE(fbrowser_skipLine("abcdef", 6) == 0);
    REQUIRE(fbrowser_skipLine("\n", 1) == 1);
}

TEST_CASE("File browser text page breaks", "[fbrowser]")
{
    struct fakePage page = { 10, 2 }; // 20 characters

    SECTION("All of a short text")
    {
        const char *text = "short text";
        REQUIRE(fbrowser_pageBreak(text, strlen(text), false, fakeFits, &page)
                == strlen(text));
        REQUIRE(fbrowser_pageBreak("", 0, false, fakeFits, &page) == 0);
    }

    SECTION("After the last space that fits")
    {
        const char *text = "one two three four five";
        const size_t n = fbrowser_pageBreak(text, strlen(text), false, fakeFits,
                                            &page);
        REQUIRE(n == strlen("one two three four "));
    }

    SECTION("A separator just past the page")
    {
        const char *text = "0123456789abcdefghij klm";
        REQUIRE(fbrowser_pageBreak(text, strlen(text), false, fakeFits, &page)
                == 21);
    }

    SECTION("After a newline")
    {
        const char *text = "line one\nlinetwoxxxxxxxxxxx";
        REQUIRE(fbrowser_pageBreak(text, strlen(text), false, fakeFits, &page)
                == strlen("line one\n"));
    }

    SECTION("A word longer than the page is cut")
    {
        const char *text = "abcdefghijklmnopqrstuvwxyz";
        REQUIRE(fbrowser_pageBreak(text, strlen(text), false, fakeFits, &page)
                == 20);
    }

    SECTION("The file goes on after the chunk")
    {
        const char *text = "ab cd";
        REQUIRE(fbrowser_pageBreak(text, strlen(text), true, fakeFits, &page)
                == 3);
    }

    SECTION("Always moves on")
    {
        struct fakePage none = { 0, 0 };
        REQUIRE(fbrowser_pageBreak("abc", 3, false, fakeFits, &none) == 1);
    }
}

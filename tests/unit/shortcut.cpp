/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/shortcut.h"

static uint8_t digit;
static struct shortcut found;

static int parse(std::string line)
{
    return shortcut_parseLine(&line[0], &digit, &found);
}

TEST_CASE("Lines of the shortcut file", "[shortcut]")
{
    REQUIRE(parse("3,menu,Net control") == 0);
    REQUIRE(digit == 3);
    REQUIRE(found.kind == SHORTCUT_MENU);
    REQUIRE(std::string(found.target) == "Net control");
    REQUIRE(parse("0,script,\"a,b\"") == 0);
    REQUIRE(digit == 0);
    REQUIRE(found.kind == SHORTCUT_SCRIPT);
    REQUIRE(std::string(found.target) == "a,b");

    REQUIRE(parse("") == 1);
    REQUIRE(parse("# 1,menu,Scope") == 1);
    for (const char *line :
         { "1,menu", "1,menu,", "x,menu,Scope", "10,menu,Scope", "1,,Scope",
           "1,macro,Scope", "1,menu,\"Scope",
           "1,menu,12345678901234567890123456789012" }) {
        INFO(line);
        REQUIRE(parse(line) == -EINVAL);
    }
    REQUIRE(parse("1,menu,1234567890123456789012345678901") == 0);
}

TEST_CASE("Shortcuts are kept in the file", "[shortcut]")
{
    char cwd[PATH_MAX];
    REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
    std::string dir = std::string(cwd) + "/shortcut_test_XXXXXX";
    REQUIRE(mkdtemp(&dir[0]) != nullptr);
    setenv("XDG_STATE_HOME", dir.c_str(), 1);
    nvm_init();
    REQUIRE(fs_format() == 0);

    struct shortcutList list;
    REQUIRE(shortcut_load(&list) == 0);
    REQUIRE(shortcut_find(1, &found) == -ENOENT);

    list.digit[1].kind = SHORTCUT_SETTING;
    strcpy(list.digit[1].target, "theme");
    list.digit[9].kind = SHORTCUT_PROFILE;
    strcpy(list.digit[9].target, "home");
    REQUIRE(shortcut_save(&list) == 0);

    REQUIRE(shortcut_find(1, &found) == 0);
    REQUIRE(found.kind == SHORTCUT_SETTING);
    REQUIRE(std::string(found.target) == "theme");
    REQUIRE(shortcut_find(9, &found) == 0);
    REQUIRE(std::string(found.target) == "home");
    REQUIRE(shortcut_find(2, &found) == -ENOENT);

    // The first line of a digit counts, bad ones are kept in a backup
    struct fsFile *file;
    const std::string text = "4,menu,GPS\n4,menu,Scope\nnonsense\n";
    REQUIRE(fs_open(&file, SHORTCUT_FILE, FS_O_WRITE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, text.data(), text.size())
            == static_cast<int>(text.size()));
    REQUIRE(fs_close(file) == 0);
    REQUIRE(shortcut_load(&list) == 0);
    REQUIRE(list.skipped == 2);
    REQUIRE(std::string(list.digit[4].target) == "GPS");
    REQUIRE(shortcut_save(&list) == 0);
    REQUIRE(list.skipped == 0);
    struct fsInfo info;
    REQUIRE(fs_stat(SHORTCUT_FILE ".bak", &info) == 0);
}

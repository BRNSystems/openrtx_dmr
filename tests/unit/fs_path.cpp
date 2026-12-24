/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/fs.h"
#include "core/fs_path.h"

TEST_CASE("Path join", "[fs][path]")
{
    char out[FS_PATH_MAX + 1];

    REQUIRE(fspath_join(out, sizeof(out), "/", "a") == 0);
    REQUIRE(strcmp(out, "/a") == 0);
    REQUIRE(fspath_join(out, sizeof(out), "/log", "current.txt") == 0);
    REQUIRE(strcmp(out, "/log/current.txt") == 0);
    REQUIRE(fspath_join(out, sizeof(out), "/a/b", "c") == 0);
    REQUIRE(strcmp(out, "/a/b/c") == 0);

    SECTION("Too long for the buffer")
    {
        char small[6];
        REQUIRE(fspath_join(small, sizeof(small), "/log", "a")
                == -ENAMETOOLONG);
        REQUIRE(fspath_join(small, sizeof(small), "/log", "") == 0);
        REQUIRE(strcmp(small, "/log/") == 0);
    }

    SECTION("Longest path")
    {
        char name[FS_PATH_MAX + 1];
        memset(name, 'n', sizeof(name));
        name[FS_PATH_MAX - 1] = '\0'; // "/" + 126 bytes = 127
        REQUIRE(fspath_join(out, sizeof(out), "/", name) == 0);
        REQUIRE(strlen(out) == FS_PATH_MAX);
        name[FS_PATH_MAX - 1] = 'n';
        name[FS_PATH_MAX] = '\0';
        REQUIRE(fspath_join(out, sizeof(out), "/", name) == -ENAMETOOLONG);
        REQUIRE(fspath_join(out, 8, "/log", "abcd") == -ENAMETOOLONG);
    }
}

TEST_CASE("Path parent and name", "[fs][path]")
{
    char path[FS_PATH_MAX + 1];

    strcpy(path, "/log/current.txt");
    REQUIRE(strcmp(fspath_name(path), "current.txt") == 0);
    fspath_parent(path);
    REQUIRE(strcmp(path, "/log") == 0);
    REQUIRE(strcmp(fspath_name(path), "log") == 0);
    fspath_parent(path);
    REQUIRE(strcmp(path, "/") == 0);
    REQUIRE(strcmp(fspath_name(path), "") == 0);
    fspath_parent(path);
    REQUIRE(strcmp(path, "/") == 0);

    strcpy(path, "/a/b/c/d");
    fspath_parent(path);
    REQUIRE(strcmp(path, "/a/b/c") == 0);
}

TEST_CASE("Name checks", "[fs][path]")
{
    char name[FS_NAME_MAX + 2];

    REQUIRE(fspath_checkName("notes.txt") == 0);
    REQUIRE(fspath_checkName("a b,c?") == 0);
    REQUIRE(fspath_checkName("...") == 0);
    REQUIRE(fspath_checkName("") == -EINVAL);
    REQUIRE(fspath_checkName(".") == -EINVAL);
    REQUIRE(fspath_checkName("..") == -EINVAL);
    REQUIRE(fspath_checkName("a/b") == -EINVAL);
    REQUIRE(fspath_checkName("/") == -EINVAL);

    memset(name, 'x', FS_NAME_MAX);
    name[FS_NAME_MAX] = '\0';
    REQUIRE(fspath_checkName(name) == 0);
    name[FS_NAME_MAX] = 'x';
    name[FS_NAME_MAX + 1] = '\0';
    REQUIRE(fspath_checkName(name) == -ENAMETOOLONG);
}

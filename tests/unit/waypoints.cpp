/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/waypoints.h"

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/waypoints_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static int parse(const std::string &text, struct waypoint *point)
{
    char line[WAYPOINTS_LINE_SIZE];

    REQUIRE(text.size() < sizeof(line));
    strcpy(line, text.c_str());
    return waypoints_parseLine(line, point);
}

TEST_CASE("Waypoint lines are parsed", "[gps][waypoints]")
{
    struct waypoint p;

    REQUIRE(parse("Home,48.1486,17.107700", &p) == 0);
    REQUIRE(std::string(p.name) == "Home");
    REQUIRE(p.latitude == 48148600);
    REQUIRE(p.longitude == 17107700);

    REQUIRE(parse("\"A, B\",-0.000001,-180", &p) == 0);
    REQUIRE(std::string(p.name) == "A, B");
    REQUIRE(p.latitude == -1);
    REQUIRE(p.longitude == -180000000);

    REQUIRE(parse("", &p) == 1);
    REQUIRE(parse("# note", &p) == 1);
    REQUIRE(parse("name,latitude,longitude", &p) == 1);

    REQUIRE(parse("Home,48.1", &p) == -EINVAL);
    REQUIRE(parse(",1,2", &p) == -EINVAL);
    REQUIRE(parse("Seventeen letters,1,2", &p) == -EINVAL);
    REQUIRE(parse("A,90.000001,0", &p) == -EINVAL);
    REQUIRE(parse("A,0,180.5", &p) == -EINVAL);
    REQUIRE(parse("A,99999999999,0", &p) == -EINVAL);
    REQUIRE(parse("A,1.2.3,0", &p) == -EINVAL);
    REQUIRE(parse("A,,0", &p) == -EINVAL);
    REQUIRE(parse("A,-,0", &p) == -EINVAL);
    REQUIRE(parse("A,N48,0", &p) == -EINVAL);
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *file;
    REQUIRE(fs_open(&file, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(file, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(file) == 0);
}

static std::string readFile(const char *path)
{
    char buf[256];
    struct fsFile *file;
    REQUIRE(fs_open(&file, path, FS_O_READ) == 0);
    const int len = fs_read(file, buf, sizeof(buf));
    REQUIRE(fs_close(file) == 0);
    REQUIRE(len >= 0);
    return std::string(buf, len);
}

TEST_CASE("Waypoints of map programs have more decimals", "[gps][waypoints]")
{
    struct waypoint p;

    REQUIRE(parse("A,48.14861234567,-17.1077009", &p) == 0);
    REQUIRE(p.latitude == 48148612);
    REQUIRE(p.longitude == -17107700);
    REQUIRE(parse("A,1.1234567x,0", &p) == -EINVAL);
}

TEST_CASE("Lines that are not understood are not lost", "[gps][waypoints]")
{
    const std::string text = "name,latitude,longitude\nA,1,2\nB,N48,3\n";
    const char *backup = WAYPOINTS_FILE ".bak";
    struct fsInfo info;
    struct waypoint p;

    freshVolume();
    REQUIRE(fs_mkdir(WAYPOINTS_DIR) == 0);
    writeFile(WAYPOINTS_FILE, text);
    REQUIRE(waypoints_mark(5, 6, &p) == 0);
    REQUIRE(readFile(backup) == text);

    // Only then: the next one does not write over it
    REQUIRE(waypoints_mark(7, 8, &p) == 0);
    REQUIRE(readFile(backup) == text);

    struct waypoints list = {};
    REQUIRE(waypoints_load(&list) == 0);
    REQUIRE(list.count == 3);
    REQUIRE(list.skipped == 0);
    waypoints_free(&list);

    REQUIRE(fs_remove(backup) == 0);
    REQUIRE(waypoints_mark(9, 9, &p) == 0);
    REQUIRE(fs_stat(backup, &info) == -ENOENT);
}

TEST_CASE("Waypoint lines round trip", "[gps][waypoints]")
{
    const struct waypoint in = { -33856784, -70000001, "16, letters long" };
    char line[WAYPOINTS_LINE_SIZE];
    struct waypoint out;

    REQUIRE(waypoints_formatLine(&in, line, sizeof(line)) == 0);
    REQUIRE(std::string(line) == "\"16, letters long\",-33.856784,-70.000001");
    REQUIRE(waypoints_parseLine(line, &out) == 0);
    REQUIRE(memcmp(&in, &out, sizeof(in)) == 0);
    REQUIRE(waypoints_formatLine(&in, line, 20) == -ENOSPC);
}

TEST_CASE("Waypoints are marked and stored", "[gps][waypoints]")
{
    struct waypoints list = {};
    struct waypoint p;

    freshVolume();
    REQUIRE(waypoints_load(&list) == 0);
    REQUIRE(list.count == 0);

    REQUIRE(waypoints_mark(1, 2, &p) == 0);
    REQUIRE(waypoints_mark(3, 4, &p) == 0);
    REQUIRE(std::string(p.name) == "WP 2");

    // The number of a removed one is used again
    REQUIRE(waypoints_load(&list) == 0);
    REQUIRE(list.count == 2);
    waypoints_remove(&list, 0);
    REQUIRE(waypoints_save(&list) == 0);
    REQUIRE(waypoints_mark(5, 6, &p) == 0);
    REQUIRE(std::string(p.name) == "WP 1");
    REQUIRE(waypoints_load(&list) == 0);
    REQUIRE(list.count == 2);
    REQUIRE(list.point[0].latitude == 3);
    REQUIRE(list.point[1].longitude == 6);

    while (list.count < WAYPOINTS_MAX)
        REQUIRE(waypoints_append(&list, &p) == 0);
    REQUIRE(waypoints_append(&list, &p) == -ENOSPC);
    REQUIRE(waypoints_save(&list) == 0);
    REQUIRE(waypoints_mark(7, 8, &p) == -ENOSPC);
    waypoints_free(&list);
    REQUIRE(list.point == nullptr);

    REQUIRE(fs_unmount() == 0);
    REQUIRE(waypoints_mark(1, 2, &p) < 0);
}

TEST_CASE("Waypoints get another name", "[gps][waypoints]")
{
    struct waypoints list = {};
    const struct waypoint p = { 48148600, 17107700, "WP 1" };
    REQUIRE(waypoints_append(&list, &p) == 0);

    for (const char *name :
         { "Home", "Well, the \"old\"", "0123456789abcdef", " Car park " })
        REQUIRE(waypoints_rename(&list, 0, name) == 0);
    REQUIRE(std::string(list.point[0].name) == "Car park");
    REQUIRE(list.point[0].latitude == 48148600);

    // Would be lost, or be read as something else
    for (const char *name : { "", "   ", "# car", "0123456789abcdefg" })
        REQUIRE(waypoints_rename(&list, 0, name) == -EINVAL);
    REQUIRE(std::string(list.point[0].name) == "Car park");
    waypoints_free(&list);
}

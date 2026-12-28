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
    REQUIRE(parse("A,1.1234567,0", &p) == -EINVAL);
    REQUIRE(parse("A,1.2.3,0", &p) == -EINVAL);
    REQUIRE(parse("A,,0", &p) == -EINVAL);
    REQUIRE(parse("A,-,0", &p) == -EINVAL);
    REQUIRE(parse("A,N48,0", &p) == -EINVAL);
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

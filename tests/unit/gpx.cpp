/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "core/gpx.h"

static struct gpxPoint makePoint(const int32_t lat, const int32_t lon,
                                 const int16_t alt)
{
    struct gpxPoint p = {};

    p.latitude = lat;
    p.longitude = lon;
    p.altitude = alt;
    p.time.year = 26;
    p.time.month = 12;
    p.time.date = 5;
    p.time.hour = 9;
    p.time.minute = 7;
    p.time.second = 3;

    return p;
}

TEST_CASE("GPX point line", "[gpx]")
{
    char buf[GPX_POINT_MAX];

    SECTION("North east")
    {
        struct gpxPoint p = makePoint(48143889, 17109722, 152);
        size_t len = gpx_point(buf, &p);
        REQUIRE(strcmp(buf, "<trkpt lat=\"48.143889\" lon=\"17.109722\">"
                            "<ele>152</ele>"
                            "<time>2026-12-05T09:07:03Z</time></trkpt>\n")
                == 0);
        REQUIRE(len == strlen(buf));
    }

    SECTION("Negative below one degree keeps its sign")
    {
        struct gpxPoint p = makePoint(-500000, -1, -12);
        gpx_point(buf, &p);
        REQUIRE(strstr(buf, "lat=\"-0.500000\" lon=\"-0.000001\"") != NULL);
        REQUIRE(strstr(buf, "<ele>-12</ele>") != NULL);
    }

    SECTION("Longest line fits")
    {
        struct gpxPoint p = makePoint(-90000000, -180000000, -32768);
        size_t len = gpx_point(buf, &p);
        REQUIRE(len < GPX_POINT_MAX);
        REQUIRE(buf[len - 1] == '\n');
    }
}

TEST_CASE("GPX header and footer make a document", "[gpx]")
{
    const char *header = gpx_header();
    const char *footer = gpx_footer();
    const size_t footerLen = strlen(footer);

    REQUIRE(strncmp(header, "<?xml", 5) == 0);
    REQUIRE(strstr(header, "<gpx version=\"1.1\"") != NULL);
    REQUIRE(strstr(header, "<trk><trkseg>") != NULL);
    REQUIRE(strncmp(footer, "</trkseg></trk>", 15) == 0);
    REQUIRE(strcmp(footer + footerLen - 7, "</gpx>\n") == 0);
}

TEST_CASE("GPX file of a day", "[gpx]")
{
    char buf[GPX_PATH_MAX];
    struct gpxPoint p = makePoint(0, 0, 0);

    gpx_path(buf, &p.time);
    REQUIRE(strcmp(buf, "/gpx/20261205.gpx") == 0);
}

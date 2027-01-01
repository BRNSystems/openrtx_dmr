/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/map.h"
#include "interfaces/nvmem.h"

static constexpr int32_t SOUTH = 50000000;
static constexpr int32_t WEST = 14000000;

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/map_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_mkdir("/gps") == 0);
}

static void writeMap(const std::string &data)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, MAP_FILE, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

static std::string number(const uint32_t value, const size_t bytes = 4)
{
    std::string text;

    for (size_t i = 0; i < bytes; i++)
        text += (char)(value >> (8 * i));
    return text;
}

/*
 * A map of one level: a cell for each string, in one row.
 */
static std::string makeMap(const std::vector<std::string> &cells,
                           const uint32_t size = 20000)
{
    std::string map = "OMAP";
    map += number(1, 1) + number(1, 1) + number(0, 2);
    map += number(SOUTH) + number(WEST) + number(size) + number(size);
    map += number(1, 2) + number(cells.size(), 2) + number(32);

    uint32_t place = 32 + (4 * (cells.size() + 1));
    std::string body;
    for (const std::string &cell : cells) {
        map += number(place);
        place += cell.size();
        body += cell;
    }
    return map + number(place) + body;
}

static size_t count(const struct mapPicture &picture, const uint8_t kind)
{
    size_t found = 0;

    for (size_t y = 0; y < MAP_HEIGHT; y++) {
        for (size_t x = 0; x < MAP_WIDTH; x++)
            found += (map_pixel(&picture, x, y) == kind) ? 1 : 0;
    }
    return found;
}

TEST_CASE("Places in the view of the map", "[map]")
{
    struct mapView view = { SOUTH, WEST, 3 }; // 20 m a pixel
    int16_t x;
    int16_t y;

    REQUIRE(map_metres(3) == 20);
    REQUIRE(map_place(&view, SOUTH, WEST, &x, &y));
    REQUIRE(x == MAP_WIDTH / 2);
    REQUIRE(y == MAP_HEIGHT / 2);
    // 556 m north, 715 m east
    REQUIRE(map_place(&view, SOUTH + 5000, WEST + 10000, &x, &y));
    REQUIRE(y == (MAP_HEIGHT / 2) - 28);
    REQUIRE(x == (MAP_WIDTH / 2) + 35);
    REQUIRE_FALSE(map_place(&view, SOUTH + 2000000, WEST, &x, &y));
    REQUIRE_FALSE(map_place(&view, -SOUTH, -170000000, &x, &y));

    map_move(&view, 35, -28);
    REQUIRE(abs(view.latitude - (SOUTH + 5000)) < 100);
    REQUIRE(abs(view.longitude - (WEST + 9790)) < 100);

    // Over the date line, and not over the pole
    view = { 84000000, 179999000, MAP_SCALES - 1 };
    map_move(&view, 60, -100);
    REQUIRE(view.longitude < -169000000);
    REQUIRE(view.latitude == 85000000);
}

TEST_CASE("Map drawn from its file", "[map]")
{
    const struct mapView view = { SOUTH + 10000, WEST + 20000, 3 };
    auto picture = std::make_unique<struct mapPicture>();

    freshVolume();
    REQUIRE(map_draw(&view, picture.get()) == -ENOENT);

    SECTION("a road through two cells, water under it, and a name")
    {
        const std::string road("\x02\x02\x00\x80\xFF\x80", 6);
        const std::string water("\x03\x02\x80\x00\x80\xFF", 6);
        const std::string name("\x04\x05\x00\x80Praha", 9);
        writeMap(makeMap({ road + water, road + name }));
        REQUIRE(map_draw(&view, picture.get()) == 0);

        // The cells are 71 pixels wide and 111 high
        REQUIRE(count(*picture, MAP_MAIN) >= 142);
        REQUIRE(count(*picture, MAP_MAIN) <= 145);
        REQUIRE(count(*picture, MAP_WATER) >= 109);
        REQUIRE(count(*picture, MAP_MINOR) == 0);
        REQUIRE(picture->nameCount == 1);
        REQUIRE(strcmp(picture->names[0].text, "Praha") == 0);
        REQUIRE(picture->names[0].x == MAP_WIDTH / 2);
    }

    SECTION("elsewhere it is empty")
    {
        const struct mapView away = { -SOUTH, -WEST, 3 };
        writeMap(makeMap({ std::string("\x01\x02\x00\x00\xFF\xFF", 6) }));
        REQUIRE(map_draw(&view, picture.get()) == 0);
        REQUIRE(count(*picture, MAP_MINOR) > 50);
        REQUIRE(map_draw(&away, picture.get()) == 0);
        REQUIRE(count(*picture, MAP_MINOR) == 0);
    }

    SECTION("no map")
    {
        writeMap("Something else, long enough to be a header and a level");
        REQUIRE(map_draw(&view, picture.get()) == -EBADMSG);
        writeMap("OMAP");
        REQUIRE(map_draw(&view, picture.get()) == -EBADMSG);
        writeMap(makeMap({ "" }, 0));
        REQUIRE(map_draw(&view, picture.get()) == -EBADMSG);
    }

    SECTION("damaged ones end")
    {
        std::string map =
            makeMap({ std::string("\x01\x02\x00\x00\xFF\xFF\x01\xFF\x01", 9),
                      std::string(50, '\xFF') });
        map[35] = '\x7F'; // The place of the first cell is out of the file
        writeMap(map);
        (void)map_draw(&view, picture.get());
        for (size_t i = 8; i < map.size(); i++) {
            map[i] ^= 0xFF;
            writeMap(map);
            (void)map_draw(&view, picture.get());
        }
        SUCCEED();
    }
}

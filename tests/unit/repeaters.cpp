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

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/repeaters.h"
#include "rtx/rtx.h"

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/repeaters_test_XXXXXX";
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

static void writeFile(const std::string &text)
{
    struct fsFile *file;
    REQUIRE(
        fs_open(&file, REPEATERS_FILE, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
        == 0);
    REQUIRE(fs_write(file, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(file) == 0);
}

static int look(struct repeaters &list)
{
    channel_t base = {};
    base.mode = OPMODE_FM;
    base.power = 1000;
    return repeaters_nearest(48000000, 17000000, &base, &list);
}

TEST_CASE("The nearest repeaters come first", "[gps][repeaters]")
{
    freshVolume();
    std::unique_ptr<struct repeaters> list(new struct repeaters());

    // 100 of them, each farther north than the next
    std::string text = "name,latitude,longitude,rx_hz\n";
    for (int i = 100; i > 0; i--)
        text += "R" + std::to_string(i) + ",48." + std::to_string(100 + i)
              + ",17,145600000\n";
    writeFile(text);

    REQUIRE(look(*list) == 0);
    REQUIRE(list->count == REPEATERS_MAX);
    REQUIRE(list->skipped == 0);
    for (size_t i = 0; i < list->count; i++) {
        const std::string name = "R" + std::to_string(i + 1);
        REQUIRE(std::string(list->entry[i].channel.name) == name);
    }
    // 0.101 degrees of latitude
    REQUIRE(list->entry[0].metres > 11200);
    REQUIRE(list->entry[0].metres < 11260);
}

TEST_CASE("The columns come in any order", "[gps][repeaters]")
{
    freshVolume();
    std::unique_ptr<struct repeaters> list(new struct repeaters());
    writeFile("# from a list\n"
              "\n"
              "Longitude,town,tx_tone,rx_can,mode,rx_hz,tx_hz,name,LATITUDE\n"
              "17.1,Here,88.5,,fm,145600000,145000000,\"FM, one\",48\n"
              "17.2,There,,3,m17,438800000,,M17 one,48\n");

    REQUIRE(look(*list) == 0);
    REQUIRE(list->count == 2);

    const channel_t &fm = list->entry[0].channel;
    REQUIRE(std::string(fm.name) == "FM, one");
    REQUIRE(fm.mode == OPMODE_FM);
    REQUIRE(fm.rx_frequency == 145600000);
    REQUIRE(fm.tx_frequency == 145000000);
    REQUIRE(fm.fm.txToneEn == 1);
    REQUIRE(fm.fm.rxToneEn == 0);
    REQUIRE(fm.power == 1000);

    const channel_t &m17 = list->entry[1].channel;
    REQUIRE(m17.mode == OPMODE_M17);
    REQUIRE(m17.m17.rxCan == 3);
    REQUIRE(m17.tx_frequency == 0);
}

TEST_CASE("Lines that are no repeater are left out", "[gps][repeaters]")
{
    freshVolume();
    std::unique_ptr<struct repeaters> list(new struct repeaters());

    REQUIRE(look(*list) == -ENOENT);
    writeFile("");
    REQUIRE(look(*list) == -EINVAL);
    writeFile("name,rx_hz\nA,145600000\n");
    REQUIRE(look(*list) == -EINVAL);

    writeFile("name,latitude,longitude,rx_hz,mode\n"
              ",48,17,145600000,fm\n"
              "No position,,17,145600000,fm\n"
              "No frequency,48,17,,fm\n"
              "Bad mode,48,17,145600000,telex\n"
              "Short,48\n"
              "Far north,91,17,145600000,fm\n"
              + std::string(300, 'x')
              + "\n"
                "Good,48,17,145600000,fm\n");
    REQUIRE(look(*list) == 0);
    REQUIRE(list->count == 1);
    REQUIRE(list->skipped == 7);
    REQUIRE(std::string(list->entry[0].channel.name) == "Good");
    REQUIRE(list->entry[0].metres == 0);
}

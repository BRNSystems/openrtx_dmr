/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "core/bmp.h"
#include "core/screenshot.h"
#include "core/utils.h"

/*
 * A bottom-up 24 bit header, BITMAPINFOHEADER, no compression.
 */
static void header24(uint8_t *h, const int32_t width, const int32_t height)
{
    memset(h, 0, BMP_HEADER_READ);
    h[0] = 'B';
    h[1] = 'M';
    putLe32(h + 10, 54);
    putLe32(h + 14, 40);
    putLe32(h + 18, (uint32_t)width);
    putLe32(h + 22, (uint32_t)height);
    putLe16(h + 26, 1);
    putLe16(h + 28, 24);
}

TEST_CASE("BMP header written and read back", "[bmp]")
{
    uint8_t h[BMP_HEADER_READ] = { 0 };
    struct bmpInfo info;

    bmp_header565(h, 160, 128);
    REQUIRE(getLe32(h + 2) == (BMP_HEADER_565 + (160 * 128 * 2)));
    REQUIRE(bmp_parse(h, BMP_HEADER_565, &info) == 0);
    REQUIRE(info.width == 160);
    REQUIRE(info.height == 128);
    REQUIRE(info.topDown);
    REQUIRE(info.format == BMP_RGB565);
    REQUIRE(info.rowBytes == 320);
    REQUIRE(info.dataOffset == BMP_HEADER_565);
}

TEST_CASE("BMP 24 bit rows and pixels", "[bmp]")
{
    uint8_t h[BMP_HEADER_READ];
    struct bmpInfo info;

    header24(h, 3, 2);
    REQUIRE(bmp_parse(h, 54, &info) == 0);
    REQUIRE(info.format == BMP_BGR24);
    REQUIRE_FALSE(info.topDown);
    REQUIRE(info.rowBytes == 12); // 9 bytes padded to 12

    // Blue, green, red: pure red, then pure blue
    const uint8_t row[12] = { 0, 0, 255, 255, 0, 0 };
    REQUIRE(bmp_pixel565(&info, row, 0) == 0xF800);
    REQUIRE(bmp_pixel565(&info, row, 1) == 0x001F);
}

TEST_CASE("BMP 16 bit RGB555 widened", "[bmp]")
{
    uint8_t h[BMP_HEADER_READ];
    struct bmpInfo info;

    header24(h, 2, 1);
    putLe16(h + 28, 16);
    REQUIRE(bmp_parse(h, 54, &info) == 0);
    REQUIRE(info.format == BMP_RGB555);

    uint8_t row[4];
    putLe16(row, 0x7FFF);
    putLe16(row + 2, 0x03E0);
    REQUIRE(bmp_pixel565(&info, row, 0) == 0xFFFF);
    REQUIRE(bmp_pixel565(&info, row, 1) == 0x07E0);
}

TEST_CASE("BMP headers refused", "[bmp]")
{
    uint8_t h[BMP_HEADER_READ];
    struct bmpInfo info;

    header24(h, 3, 2);
    SECTION("Not a bitmap")
    {
        h[0] = 'X';
        REQUIRE(bmp_parse(h, 54, &info) == -EINVAL);
    }
    SECTION("Cut short")
    {
        REQUIRE(bmp_parse(h, 20, &info) == -EINVAL);
    }
    SECTION("Palette")
    {
        putLe16(h + 28, 8);
        REQUIRE(bmp_parse(h, 54, &info) == -ENOTSUP);
    }
    SECTION("Compressed")
    {
        putLe32(h + 30, 1);
        REQUIRE(bmp_parse(h, 54, &info) == -ENOTSUP);
    }
    SECTION("Too wide")
    {
        putLe32(h + 18, BMP_MAX_WIDTH + 1);
        REQUIRE(bmp_parse(h, 54, &info) == -ENOTSUP);
    }
    SECTION("Empty")
    {
        putLe32(h + 22, 0);
        REQUIRE(bmp_parse(h, 54, &info) == -EINVAL);
    }
}

TEST_CASE("Screenshot names", "[bmp][screenshot]")
{
    REQUIRE(screenshot_number("scr0001.bmp") == 1);
    REQUIRE(screenshot_number("scr9999.bmp") == 9999);
    REQUIRE(screenshot_number("scr001.bmp") == -1);
    REQUIRE(screenshot_number("scr0a01.bmp") == -1);
    REQUIRE(screenshot_number("img0001.bmp") == -1);
    REQUIRE(screenshot_number("scr0001.txt") == -1);
}

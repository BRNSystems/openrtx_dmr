/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <vector>

extern "C" {
#include "interfaces/nvmem.h"
}
#include "core/bmp.h"
#include "core/fs.h"
#include "core/sstv_image.h"

static constexpr uint16_t PIX_RED = 0xF800U;
static constexpr uint16_t PIX_BLUE = 0x001FU;

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/sstv_image_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

/*
 * A top-down RGB565 bitmap: the left half red, the right half blue.
 */
static void writeBitmap(const char *path, const uint16_t width,
                        const uint16_t height)
{
    std::vector<uint8_t> data(BMP_HEADER_565);
    bmp_header565(data.data(), width, height);
    for (uint16_t y = 0; y < height; y++) {
        for (uint16_t x = 0; x < width; x++) {
            const uint16_t p = (x < (width / 2U)) ? PIX_RED : PIX_BLUE;
            data.push_back((uint8_t)p);
            data.push_back((uint8_t)(p >> 8));
        }
    }

    struct fsFile *f;
    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

TEST_CASE("SSTV image: a bitmap of the picture's size", "[sstv]")
{
    freshVolume();
    writeBitmap("/a.bmp", SSTV_IMAGE_WIDTH, SSTV_IMAGE_HEIGHT);

    struct sstvImage image;
    REQUIRE(sstvImage_load(&image, "/a.bmp") == 0);
    REQUIRE(sstvImage_pixel(&image, 0, 0) == 0xFF0000U);
    REQUIRE(sstvImage_pixel(&image, 79, 127) == 0xFF0000U);
    REQUIRE(sstvImage_pixel(&image, 80, 64) == 0x0000FFU);
    sstvImage_free(&image);
}

TEST_CASE("SSTV image: a wide bitmap is fitted with bars", "[sstv]")
{
    freshVolume();
    // 320 x 64 fits as 160 x 32, centred: rows 48 to 79
    writeBitmap("/wide.bmp", 320U, 64U);

    struct sstvImage image;
    REQUIRE(sstvImage_load(&image, "/wide.bmp") == 0);
    REQUIRE(sstvImage_pixel(&image, 10, 47) == 0U);
    REQUIRE(sstvImage_pixel(&image, 10, 48) == 0xFF0000U);
    REQUIRE(sstvImage_pixel(&image, 150, 79) == 0x0000FFU);
    REQUIRE(sstvImage_pixel(&image, 150, 80) == 0U);
    sstvImage_free(&image);
}

TEST_CASE("SSTV image: files that are no bitmaps", "[sstv]")
{
    freshVolume();
    struct sstvImage image;
    REQUIRE(sstvImage_load(&image, "/missing.bmp") == -ENOENT);
    REQUIRE(image.reader == nullptr);

    struct fsFile *f;
    REQUIRE(fs_open(&f, "/t.bmp", FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, "hello", 5) == 5);
    REQUIRE(fs_close(f) == 0);
    REQUIRE(sstvImage_load(&image, "/t.bmp") == -EINVAL);
}

TEST_CASE("SSTV image: a bitmap cut short is refused when opened", "[sstv]")
{
    freshVolume();
    std::vector<uint8_t> data(BMP_HEADER_565);
    bmp_header565(data.data(), SSTV_IMAGE_WIDTH, SSTV_IMAGE_HEIGHT);
    data.resize(data.size() + 10U * SSTV_IMAGE_WIDTH * 2U, 0x00);

    struct fsFile *f;
    REQUIRE(fs_open(&f, "/short.bmp", FS_O_WRITE | FS_O_CREATE) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);

    struct sstvImage image;
    REQUIRE(sstvImage_load(&image, "/short.bmp") == -EINVAL);
    REQUIRE(image.reader == nullptr);
}

TEST_CASE("SSTV image: rows read in the encoder's order", "[sstv]")
{
    freshVolume();
    writeBitmap("/seq.bmp", SSTV_IMAGE_WIDTH, SSTV_IMAGE_HEIGHT);

    struct sstvImage image;
    REQUIRE(sstvImage_load(&image, "/seq.bmp") == 0);
    for (uint16_t y = 0; y < SSTV_IMAGE_HEIGHT; y++) {
        REQUIRE(sstvImage_pixel(&image, 0, y) == 0xFF0000U);
        REQUIRE(sstvImage_pixel(&image, SSTV_IMAGE_WIDTH - 1U, y)
                == 0x0000FFU);
    }
    sstvImage_free(&image);
}

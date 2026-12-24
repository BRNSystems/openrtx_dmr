/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/sstv_file.h"
#include "interfaces/nvmem.h"

/*
 * The pictures go to the emulator's file system volume, as in the file
 * system tests: a 16 MiB file behaving as NOR flash, in a fresh directory.
 */
static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/sstv_save_test_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    opened = true;
}

// A fresh, empty, mounted volume
static void freshVolume()
{
    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static std::string readFile(const std::string &path)
{
    struct fsFile *f;
    std::string data;
    char buf[512];
    int n;

    REQUIRE(fs_open(&f, path.c_str(), FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        data.append(buf, n);
    REQUIRE(n == 0);
    REQUIRE(fs_close(f) == 0);

    return data;
}

static void writeFile(const std::string &path, const std::string &data)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path.c_str(), FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
            == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

static std::set<std::string> listDir(const char *path)
{
    struct fsDir *d;
    struct fsInfo info;
    std::set<std::string> names;
    int ret;

    REQUIRE(fs_dirOpen(&d, path) == 0);
    while ((ret = fs_dirRead(d, &info)) == 1)
        names.insert(info.name);
    REQUIRE(ret == 0);
    REQUIRE(fs_dirClose(d) == 0);

    return names;
}

static uint32_t le32(const std::string &data, const size_t offset)
{
    uint32_t v = 0;

    for (size_t i = 0; i < 4; i++)
        v |= (uint32_t)(uint8_t)data[offset + i] << (8 * i);

    return v;
}

static uint16_t le16(const std::string &data, const size_t offset)
{
    return (uint8_t)data[offset] | ((uint8_t)data[offset + 1] << 8);
}

// Row y of a test picture: pixel x is y * 256 + x
static std::vector<uint16_t> testRow(const uint16_t y)
{
    std::vector<uint16_t> row(SSTV_FILE_WIDTH);

    for (size_t x = 0; x < SSTV_FILE_WIDTH; x++)
        row[x] = (uint16_t)((y * 256) + x);

    return row;
}

// An empty picture file of that name
static void makePicture(const char *name)
{
    struct fsFile *f;

    REQUIRE(sstvFile_create(&f, name) == 0);
    REQUIRE(fs_close(f) == 0);
}

TEST_CASE("SSTV file: the header is a 16-bit top-down bitmap", "[sstv][file]")
{
    uint8_t raw[SSTV_FILE_HEADER_BYTES];
    sstvFile_header(raw);
    const std::string h((const char *)raw, sizeof(raw));

    REQUIRE(h.substr(0, 2) == "BM");
    REQUIRE(le32(h, 2) == 41026);
    REQUIRE(le32(h, 2) == SSTV_FILE_BYTES);
    REQUIRE(le32(h, 10) == 66);
    REQUIRE(le32(h, 14) == 40);
    REQUIRE(le32(h, 18) == 160);
    REQUIRE((int32_t)le32(h, 22) == -128);
    REQUIRE(le16(h, 26) == 1);
    REQUIRE(le16(h, 28) == 16);
    REQUIRE(le32(h, 30) == 3);
    REQUIRE(le32(h, 34) == 128 * 320);
    REQUIRE(le32(h, 54) == 0xF800);
    REQUIRE(le32(h, 58) == 0x07E0);
    REQUIRE(le32(h, 62) == 0x001F);
}

TEST_CASE("SSTV file: rows written are read back", "[sstv][file]")
{
    freshVolume();

    struct fsFile *f;
    const char *name = "00001_m1.bmp";
    REQUIRE(sstvFile_create(&f, name) == 0);
    for (uint16_t y = 0; y < 3; y++)
        REQUIRE(sstvFile_writeRow(f, testRow(y).data()) == 0);
    REQUIRE(sstvFile_writeRow(f, nullptr) == 0);
    REQUIRE(fs_close(f) == 0);

    REQUIRE(sstvFile_create(&f, name) == -EEXIST);

    const std::string data = readFile("/sstv/00001_m1.bmp");
    REQUIRE(data.size() == SSTV_FILE_HEADER_BYTES + 4 * SSTV_FILE_ROW_BYTES);
    // Row 2 pixel 1, little-endian
    REQUIRE(le16(data, SSTV_FILE_HEADER_BYTES + 2 * SSTV_FILE_ROW_BYTES + 2)
            == 2 * 256 + 1);

    REQUIRE(sstvFile_open(&f, name) == 0);
    std::vector<uint16_t> row(SSTV_FILE_WIDTH);
    REQUIRE(sstvFile_readRow(f, 2, row.data()) == 0);
    REQUIRE(row == testRow(2));
    REQUIRE(sstvFile_readRow(f, 0, row.data()) == 0);
    REQUIRE(row == testRow(0));

    // A black row, and rows past the end of the short file
    const std::vector<uint16_t> black(SSTV_FILE_WIDTH, 0);
    REQUIRE(sstvFile_readRow(f, 3, row.data()) == 0);
    REQUIRE(row == black);
    row.assign(SSTV_FILE_WIDTH, 0xFFFF);
    REQUIRE(sstvFile_readRow(f, 127, row.data()) == 0);
    REQUIRE(row == black);
    REQUIRE(fs_close(f) == 0);
}

TEST_CASE("SSTV file: other files are refused", "[sstv][file]")
{
    freshVolume();

    struct fsFile *f;
    REQUIRE(sstvFile_open(&f, "00001_m1.bmp") == -ENOENT);

    REQUIRE(fs_mkdir("/sstv") == 0);
    writeFile("/sstv/00002_m1.bmp", "BM short");
    REQUIRE(sstvFile_open(&f, "00002_m1.bmp") == -EINVAL);
    REQUIRE(f == nullptr);

    // A 24-bit bitmap of the same size is not this format
    uint8_t raw[SSTV_FILE_HEADER_BYTES];
    sstvFile_header(raw);
    raw[28] = 24;
    writeFile("/sstv/00003_m1.bmp",
              std::string((const char *)raw, sizeof(raw)));
    REQUIRE(sstvFile_open(&f, "00003_m1.bmp") == -EINVAL);
}

TEST_CASE("SSTV file: names", "[sstv][file]")
{
    char name[SSTV_FILE_NAME_MAX + 1];
    datetime_t time = {};
    time.hour = 15;
    time.minute = 30;
    time.date = 24;
    time.month = 12;
    time.year = 26;

    sstvFile_name(name, 17, &time, "M1");
    REQUIRE(std::string(name) == "00017_20261224-1530_m1.bmp");
    sstvFile_name(name, 17, nullptr, "PD120");
    REQUIRE(std::string(name) == "00017_pd120.bmp");

    // The longest mode name fills the name exactly
    sstvFile_name(name, 99999, &time, "SC2-180");
    REQUIRE(std::string(name) == "99999_20261224-1530_sc2-180.bmp");
    REQUIRE(strlen(name) == SSTV_FILE_NAME_MAX);

    // A clock never set
    time.month = 0;
    sstvFile_name(name, 3, &time, "M1");
    REQUIRE(std::string(name) == "00003_m1.bmp");

    REQUIRE(sstvFile_number("00017_20261224-1530_m1.bmp") == 17);
    REQUIRE(sstvFile_number("00017_m1.bmp") == 17);
    REQUIRE(sstvFile_number("99999_.bmp") == 99999);
    REQUIRE(sstvFile_number("0017_m1.bmp") == -EINVAL);
    REQUIRE(sstvFile_number("00017-m1.bmp") == -EINVAL);
    REQUIRE(sstvFile_number("00017_m1.png") == -EINVAL);
    REQUIRE(sstvFile_number("0a017_m1.bmp") == -EINVAL);
    REQUIRE(sstvFile_number("notes.txt") == -EINVAL);
    REQUIRE(sstvFile_number("") == -EINVAL);
}

TEST_CASE("SSTV file: scan, prune and list", "[sstv][file]")
{
    freshVolume();

    struct sstvFileScan scan;
    REQUIRE(sstvFile_scan(&scan) == 0);
    REQUIRE(scan.count == 0);
    REQUIRE(scan.highest == 0);

    struct sstvFileName names[3];
    REQUIRE(sstvFile_list(names, 3) == 0);

    makePicture("00004_m1.bmp");
    makePicture("00002_s1.bmp");
    makePicture("00010_r36.bmp");
    makePicture("00007_m1.bmp");
    writeFile("/sstv/notes.txt", "kept");
    writeFile("/sstv/00001_m1.png", "kept");
    REQUIRE(fs_mkdir("/sstv/00003_dir.bmp") == 0);

    REQUIRE(sstvFile_scan(&scan) == 0);
    REQUIRE(scan.count == 4);
    REQUIRE(scan.lowest == 2);
    REQUIRE(scan.highest == 10);
    REQUIRE(std::string(scan.oldest) == "00002_s1.bmp");

    REQUIRE(sstvFile_list(names, 3) == 3);
    REQUIRE(names[0].number == 10);
    REQUIRE(std::string(names[0].name) == "00010_r36.bmp");
    REQUIRE(names[1].number == 7);
    REQUIRE(names[2].number == 4);

    REQUIRE(sstvFile_prune(5) == 0);
    REQUIRE(sstvFile_prune(2) == 2);
    REQUIRE(listDir("/sstv")
            == std::set<std::string>{ "00007_m1.bmp", "00010_r36.bmp",
                                      "notes.txt", "00001_m1.png",
                                      "00003_dir.bmp" });
    REQUIRE(sstvFile_prune(0) == 2);
    REQUIRE(sstvFile_scan(&scan) == 0);
    REQUIRE(scan.count == 0);
}

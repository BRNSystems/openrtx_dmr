/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/nvmem_access.h"
#include "drivers/NVM/posix_file.h"
#include "interfaces/nvmem.h"
#include "hwconfig.h"

/*
 * The file system runs on the Linux NVM table, area CONFIG_FLASH_FS_AREA: a
 * 16 MiB file behaving as NOR flash, in a fresh directory, never the
 * emulator's own.
 */
static constexpr size_t FLASH_SIZE = 16 * 1024 * 1024;
static constexpr size_t BLOCK_SIZE = 4096;

static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/fs_test_XXXXXX";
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
    REQUIRE(fs_isMounted());
}

static void writeFile(const char *path, const std::string &text)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}

static std::string readFile(const char *path)
{
    struct fsFile *f;
    std::string text;
    char buf[100];
    int n;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        text.append(buf, n);
    REQUIRE(n == 0);
    REQUIRE(fs_close(f) == 0);

    return text;
}

static std::set<std::string> list(const char *path)
{
    struct fsDir *d;
    struct fsInfo info;
    std::set<std::string> names;
    int ret;

    REQUIRE(fs_dirOpen(&d, path) == 0);
    while ((ret = fs_dirRead(d, &info)) == 1)
        names.insert(std::string(info.name)
                     + ((info.type == FS_TYPE_DIR) ? "/" : ""));
    REQUIRE(ret == 0);
    REQUIRE(fs_dirClose(d) == 0);

    return names;
}

TEST_CASE("File system: a blank volume does not mount", "[fs]")
{
    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);

    // The superblocks are in the first two blocks
    REQUIRE(nvm_erase(CONFIG_FLASH_FS_AREA, 0, 0, 2 * BLOCK_SIZE) == 0);
    REQUIRE(fs_mount() == -ENODEV);
    REQUIRE_FALSE(fs_isMounted());
    REQUIRE(fs_unmount() == -ENODEV);

    struct fsFile *f;
    struct fsInfo info;
    struct fsUsage usage;
    REQUIRE(fs_open(&f, "/a", FS_O_READ) == -ENODEV);
    REQUIRE(f == nullptr);
    REQUIRE(fs_stat("/", &info) == -ENODEV);
    REQUIRE(fs_mkdir("/d") == -ENODEV);
    REQUIRE(fs_remove("/a") == -ENODEV);
    REQUIRE(fs_rename("/a", "/b") == -ENODEV);
    REQUIRE(fs_usage(&usage) == -ENODEV);
}

TEST_CASE("File system: files survive a remount", "[fs]")
{
    freshVolume();

    writeFile("/hello.txt", "Hello, littlefs");
    REQUIRE(fs_mount() == -EBUSY);
    REQUIRE(fs_unmount() == 0);
    REQUIRE_FALSE(fs_isMounted());

    REQUIRE(fs_mount() == 0);
    REQUIRE(readFile("/hello.txt") == "Hello, littlefs");

    struct fsInfo info;
    REQUIRE(fs_stat("/hello.txt", &info) == 0);
    REQUIRE(info.type == FS_TYPE_FILE);
    REQUIRE(info.size == 15);
    REQUIRE(std::string(info.name) == "hello.txt");
}

TEST_CASE("File system: append, seek and size", "[fs]")
{
    freshVolume();

    writeFile("/log", "one\n");

    struct fsFile *f;
    REQUIRE(fs_open(&f, "/log", FS_O_WRITE | FS_O_APPEND) == 0);
    REQUIRE(fs_write(f, "two\n", 4) == 4);
    REQUIRE(fs_size(f) == 8);
    REQUIRE(fs_close(f) == 0);
    REQUIRE(readFile("/log") == "one\ntwo\n");

    char buf[3] = {};
    REQUIRE(fs_open(&f, "/log", FS_O_READ) == 0);
    REQUIRE(fs_seek(f, 4) == 0);
    REQUIRE(fs_read(f, buf, 3) == 3);
    REQUIRE(std::string(buf, 3) == "two");
    REQUIRE(fs_seek(f, 8) == 0);
    REQUIRE(fs_read(f, buf, 3) == 0);
    REQUIRE(fs_close(f) == 0);

    // Truncate on open
    writeFile("/log", "new");
    REQUIRE(readFile("/log") == "new");

    // Truncate an open file, shorter then longer, and write in place
    REQUIRE(fs_open(&f, "/log", FS_O_READ | FS_O_WRITE) == 0);
    REQUIRE(fs_truncate(f, 2) == 0);
    REQUIRE(fs_size(f) == 2);
    REQUIRE(fs_truncate(f, 4) == 0);
    REQUIRE(fs_seek(f, 3) == 0);
    REQUIRE(fs_write(f, "x", 1) == 1);
    REQUIRE(fs_close(f) == 0);
    REQUIRE(readFile("/log") == std::string("ne\0x", 4));
}

TEST_CASE("File system: directories, rename and remove", "[fs]")
{
    freshVolume();

    REQUIRE(fs_mkdir("/log") == 0);
    REQUIRE(fs_mkdir("/log") == -EEXIST);
    writeFile("/log/current.txt", "a");
    writeFile("/log/previous.txt", "b");
    writeFile("/notes.txt", "c");

    REQUIRE(list("/") == std::set<std::string>({ "log/", "notes.txt" }));
    REQUIRE(list("/log")
            == std::set<std::string>({ "current.txt", "previous.txt" }));

    struct fsInfo info;
    REQUIRE(fs_stat("/log", &info) == 0);
    REQUIRE(info.type == FS_TYPE_DIR);
    REQUIRE(info.size == 0);

    // Rename replaces an existing file
    REQUIRE(fs_rename("/log/current.txt", "/log/previous.txt") == 0);
    REQUIRE(readFile("/log/previous.txt") == "a");
    REQUIRE(fs_stat("/log/current.txt", &info) == -ENOENT);

    REQUIRE(fs_remove("/log") == -ENOTEMPTY);
    REQUIRE(fs_remove("/log/previous.txt") == 0);
    REQUIRE(fs_remove("/log") == 0);
    REQUIRE(fs_remove("/log") == -ENOENT);
    REQUIRE(list("/") == std::set<std::string>({ "notes.txt" }));
}

TEST_CASE("File system: errors", "[fs]")
{
    freshVolume();

    struct fsFile *f;
    struct fsDir *d;
    REQUIRE(fs_open(&f, "/missing", FS_O_READ) == -ENOENT);
    REQUIRE(fs_open(&f, "/no/such/dir", FS_O_WRITE | FS_O_CREATE) == -ENOENT);
    REQUIRE(fs_dirOpen(&d, "/missing") == -ENOENT);

    writeFile("/a", "x");
    REQUIRE(fs_open(&f, "/a", FS_O_WRITE | FS_O_CREATE | FS_O_EXCL) == -EEXIST);
    REQUIRE(fs_dirOpen(&d, "/a") == -ENOTDIR);
    REQUIRE(fs_mkdir("/d") == 0);
    REQUIRE(fs_open(&f, "/d", FS_O_READ) == -EISDIR);

    std::string longName(FS_NAME_MAX + 1, 'n');
    REQUIRE(fs_open(&f, ("/" + longName).c_str(), FS_O_WRITE | FS_O_CREATE)
            == -ENAMETOOLONG);
    longName.pop_back();
    writeFile(("/" + longName).c_str(), "ok");

    // Open files and directories keep the volume mounted
    REQUIRE(fs_open(&f, "/a", FS_O_READ) == 0);
    REQUIRE(fs_unmount() == -EBUSY);
    REQUIRE(fs_format() == -EBUSY);
    REQUIRE(fs_close(f) == 0);
    REQUIRE(fs_dirOpen(&d, "/") == 0);
    REQUIRE(fs_unmount() == -EBUSY);
    REQUIRE(fs_dirClose(d) == 0);
    REQUIRE(fs_unmount() == 0);
}

TEST_CASE("File system: a file over many blocks, and usage", "[fs]")
{
    freshVolume();

    struct fsUsage usage;
    REQUIRE(fs_usage(&usage) == 0);
    REQUIRE(usage.blockSize == BLOCK_SIZE);
    REQUIRE(usage.blockCount == FLASH_SIZE / BLOCK_SIZE);
    uint32_t emptyUsed = usage.blocksUsed;
    REQUIRE(emptyUsed >= 2);

    std::string data;
    for (size_t i = 0; i < 40000; i++)
        data.push_back((char)((i * 31) ^ (i >> 8)));

    // Written in odd-sized chunks, read back whole
    struct fsFile *f;
    REQUIRE(fs_open(&f, "/big.bin", FS_O_WRITE | FS_O_CREATE) == 0);
    for (size_t pos = 0; pos < data.size(); pos += 333) {
        size_t n = std::min<size_t>(333, data.size() - pos);
        REQUIRE(fs_write(f, data.data() + pos, n) == (int)n);
    }
    REQUIRE(fs_close(f) == 0);

    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
    REQUIRE(readFile("/big.bin") == data);

    REQUIRE(fs_usage(&usage) == 0);
    REQUIRE(usage.blocksUsed >= emptyUsed + (40000 / BLOCK_SIZE));

    REQUIRE(fs_remove("/big.bin") == 0);
    REQUIRE(fs_usage(&usage) == 0);
    REQUIRE(usage.blocksUsed < emptyUsed + 2);
}

TEST_CASE("File system: a discarded file stays as it was", "[fs]")
{
    const std::string data(9000, 'x'); // More than two blocks
    struct fsFile *f;
    char buf[8];

    openNvm();
    if (!fs_isMounted())
        REQUIRE(fs_format() == 0);
    for (const char *path : { "/discard", "/discard-new" }) {
        const bool old = strcmp(path, "/discard") == 0;
        if (old) {
            REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE) == 0);
            REQUIRE(fs_write(f, "old", 3) == 3);
            REQUIRE(fs_close(f) == 0);
        }
        REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
        REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
        fs_discard(f);

        // Nothing is open any more
        REQUIRE(fs_unmount() == 0);
        REQUIRE(fs_mount() == 0);
        REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
        REQUIRE(fs_size(f) == (old ? 3 : 0));
        REQUIRE(fs_read(f, buf, sizeof(buf)) == (old ? 3 : 0));
        REQUIRE(fs_close(f) == 0);
    }
}

TEST_CASE("File system: format empties the volume", "[fs]")
{
    freshVolume();

    writeFile("/a", "x");
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_isMounted());
    REQUIRE(list("/").empty());

    // Unmounted, it formats too
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_isMounted());
}

TEST_CASE("File system: the generation counts the changes", "[fs]")
{
    freshVolume();

    uint32_t gen = fs_generation();
    writeFile("/a", "x");
    REQUIRE(fs_generation() == gen);
    REQUIRE(fs_rename("/a", "/b") == 0);
    REQUIRE(fs_generation() != gen);

    gen = fs_generation();
    REQUIRE(fs_remove("/b") == 0);
    REQUIRE(fs_generation() != gen);

    gen = fs_generation();
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_generation() != gen);

    gen = fs_generation();
    REQUIRE(fs_mount() == 0);
    REQUIRE(fs_generation() != gen);

    gen = fs_generation();
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_generation() != gen);
}

/*
 * Replace a file through a temporary name, as the users of the volume do;
 * errors are expected once the power is cut.
 */
static void replaceFile(const char *path, const char *tmp,
                        const std::string &text)
{
    struct fsFile *f;

    if (fs_open(&f, tmp, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) < 0)
        return;
    int written = fs_write(f, text.data(), text.size());
    int closed = fs_close(f);
    if ((written == (int)text.size()) && (closed == 0))
        fs_rename(tmp, path);
}

TEST_CASE("File system: a file replaced through a rename survives power cuts",
          "[fs]")
{
    const std::string oldText(3000, 'o');
    const std::string newText(5000, 'n');

    freshVolume();
    writeFile("/keep", "other file");
    writeFile("/data", oldText);
    REQUIRE(fs_unmount() == 0);

    // The flash after a cut stays as the cut left it for the next round, as
    // on a radio restarted after each cut
    bool completed = false;
    for (long ops = 0; !completed; ops++) {
        REQUIRE(fs_mount() == 0);
        posixFlash_cutAfter(ops);
        replaceFile("/data", "/data.tmp", newText);
        completed = !posixFlash_cutHappened();
        posixFlash_cutAfter(-1);
        REQUIRE(fs_unmount() == 0);

        REQUIRE(fs_mount() == 0);
        const std::string text = readFile("/data");
        REQUIRE(((text == oldText) || (text == newText)));
        REQUIRE(readFile("/keep") == "other file");
        if (completed)
            REQUIRE(text == newText);

        // Back to the old content for the next cut
        if (text == newText)
            writeFile("/data", oldText);
        REQUIRE(fs_unmount() == 0);
        REQUIRE(ops < 1000);
    }
    REQUIRE(fs_mount() == 0);
}

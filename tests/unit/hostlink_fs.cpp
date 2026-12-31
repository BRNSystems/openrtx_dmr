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
#include <map>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/hostlink.h"
#include "core/hostlink_fs.h"
#include "core/hostlink_nvm.h"
#include "core/nvmem_access.h"
#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "hwconfig.h"

/*
 * The commands run on the flash file system of the Linux target, in a fresh
 * directory, never the emulator's own state.
 */
static constexpr size_t BLOCK_SIZE = 4096;
static constexpr size_t BLOCK_COUNT = 4096; // 16 MiB

using Bytes = std::vector<uint8_t>;

/*
 * The flash operations of littlefs, counted, and made to fail on demand: the
 * linker puts these in front of the NVM layer (--wrap, in meson.build).
 */
struct FlashCount {
    size_t reads;
    size_t writes;
    size_t erases;
};

static struct FlashCount flashCount;
static bool flashFails;
static size_t failAfter; ///< This many programs more, then one fails. 0: off.

extern "C" {
int __real_nvm_read(const uint32_t dev, const uint32_t part, uint32_t address,
                    void *data, size_t len);
int __real_nvm_write(const uint32_t dev, const uint32_t part, uint32_t address,
                     const void *data, size_t len);
int __real_nvm_erase(const uint32_t dev, const uint32_t part, uint32_t address,
                     size_t size);

int __wrap_nvm_read(const uint32_t dev, const uint32_t part, uint32_t address,
                    void *data, size_t len)
{
    flashCount.reads++;
    return __real_nvm_read(dev, part, address, data, len);
}

int __wrap_nvm_write(const uint32_t dev, const uint32_t part, uint32_t address,
                     const void *data, size_t len)
{
    flashCount.writes++;
    if (flashFails || ((failAfter != 0) && (--failAfter == 0)))
        return -EIO;
    return __real_nvm_write(dev, part, address, data, len);
}

int __wrap_nvm_erase(const uint32_t dev, const uint32_t part, uint32_t address,
                     size_t size)
{
    flashCount.erases++;
    if (flashFails)
        return -EIO;
    return __real_nvm_erase(dev, part, address, size);
}
}

static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/hostlink_fs_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    opened = true;
}

static int run(const uint8_t cmd, const Bytes &arg, Bytes &resp)
{
    size_t len = 0;

    resp.assign(HOSTLINK_FS_READ_MAX, 0);
    int ret = hostlink_fsCommand(cmd, arg.data(), arg.size(), resp.data(),
                                 &len);
    resp.resize(len);

    return ret;
}

static Bytes text(const std::string &s)
{
    return Bytes(s.begin(), s.end());
}

static Bytes cat(Bytes a, const Bytes &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

static Bytes le16(const uint16_t v)
{
    return { (uint8_t)(v & 0xFF), (uint8_t)(v >> 8) };
}

static Bytes le32(const uint32_t v)
{
    Bytes b(4);
    putLe32(b.data(), v);
    return b;
}

static Bytes writeArg(const uint32_t offset, const std::string &path,
                      const Bytes &data)
{
    Bytes arg = le32(offset);
    arg.push_back(path.size());
    return cat(cat(arg, text(path)), data);
}

static Bytes readArg(const uint32_t offset, const uint16_t count,
                     const std::string &path)
{
    return cat(cat(le32(offset), le16(count)), text(path));
}

static Bytes formatArg()
{
    return text(HOSTLINK_FS_FORMAT_WORD);
}

// name -> (type, size)
static std::map<std::string, std::pair<uint8_t, uint32_t>>
parseList(const Bytes &resp)
{
    std::map<std::string, std::pair<uint8_t, uint32_t>> out;

    for (size_t i = 0; i < resp.size();) {
        REQUIRE(i + 6 <= resp.size());
        uint8_t type = resp[i];
        uint32_t size = getLe32(resp.data() + i + 1);
        size_t nameLen = resp[i + 5];
        REQUIRE(i + 6 + nameLen <= resp.size());
        out[std::string(resp.begin() + i + 6,
                        resp.begin() + i + 6 + nameLen)] = { type, size };
        i += 6 + nameLen;
    }

    return out;
}

static void freshVolume()
{
    Bytes resp;

    openNvm();
    REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, formatArg(), resp) == 0);
}

TEST_CASE("Host link FS refuses everything without a volume", "[hostlink][fs]")
{
    Bytes resp;

    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(nvm_erase(CONFIG_FLASH_FS_AREA, 0, 0, 2 * BLOCK_SIZE) == 0);

    REQUIRE(run(HOSTLINK_CMD_FS_INFO, {}, resp) == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_LIST, cat(le16(0), text("/")), resp)
            == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/"), resp) == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(0, 10, "/a"), resp) == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/a", text("x")), resp)
            == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_MKDIR, text("/d"), resp) == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_REMOVE, text("/a"), resp) == -ENODEV);

    // Formatting needs the word
    REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, {}, resp) == -EINVAL);
    REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, text("FORMA"), resp) == -EINVAL);
    REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, text("format"), resp) == -EINVAL);
    REQUIRE_FALSE(fs_isMounted());
    REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, formatArg(), resp) == 0);
    REQUIRE(fs_isMounted());
}

TEST_CASE("Host link FS info", "[hostlink][fs]")
{
    Bytes resp;

    freshVolume();
    REQUIRE(run(HOSTLINK_CMD_FS_INFO, {}, resp) == 0);
    REQUIRE(resp.size() == 12);
    REQUIRE(getLe32(resp.data()) == BLOCK_SIZE);
    REQUIRE(getLe32(resp.data() + 4) == BLOCK_COUNT);
    REQUIRE(getLe32(resp.data() + 8) >= 2);
    REQUIRE(run(HOSTLINK_CMD_FS_INFO, { 0 }, resp) == -EINVAL);
}

TEST_CASE("Host link FS write in chunks and read back", "[hostlink][fs]")
{
    Bytes resp;

    freshVolume();

    Bytes data(1000);
    for (size_t i = 0; i < data.size(); i++)
        data[i] = (i * 13) ^ (i >> 3);

    for (size_t pos = 0; pos < data.size(); pos += HOSTLINK_FS_WRITE_MAX) {
        size_t n = std::min<size_t>(HOSTLINK_FS_WRITE_MAX, data.size() - pos);
        Bytes chunk(data.begin() + pos, data.begin() + pos + n);
        REQUIRE(
            run(HOSTLINK_CMD_FS_WRITE, writeArg(pos, "/data.bin", chunk), resp)
            == 0);
    }

    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/data.bin"), resp) == 0);
    REQUIRE(resp.size() == 5);
    REQUIRE(resp[0] == FS_TYPE_FILE);
    REQUIRE(getLe32(resp.data() + 1) == data.size());

    Bytes back;
    for (uint32_t pos = 0;; pos += HOSTLINK_FS_READ_MAX) {
        REQUIRE(run(HOSTLINK_CMD_FS_READ,
                    readArg(pos, HOSTLINK_FS_READ_MAX, "/data.bin"), resp)
                == 0);
        if (resp.empty())
            break;
        back.insert(back.end(), resp.begin(), resp.end());
    }
    REQUIRE(back == data);

    // Reads in the middle and past the end
    REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(990, 100, "/data.bin"), resp)
            == 0);
    REQUIRE(resp == Bytes(data.begin() + 990, data.end()));
    REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(5000, 10, "/data.bin"), resp)
            == 0);
    REQUIRE(resp.empty());

    // Appending at the wrong offset is refused, offset 0 starts anew
    REQUIRE(
        run(HOSTLINK_CMD_FS_WRITE, writeArg(999, "/data.bin", text("x")), resp)
        == -EINVAL);
    REQUIRE(
        run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/data.bin", text("new")), resp)
        == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(0, 100, "/data.bin"), resp) == 0);
    REQUIRE(resp == text("new"));

    // An empty file, and appending to a file that does not exist
    REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/empty", {}), resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/empty"), resp) == 0);
    REQUIRE(getLe32(resp.data() + 1) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(3, "/none", text("x")), resp)
            == -ENOENT);
}

TEST_CASE("Host link FS directories, list, rename and remove", "[hostlink][fs]")
{
    Bytes resp;

    freshVolume();

    REQUIRE(run(HOSTLINK_CMD_FS_MKDIR, text("/log"), resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_MKDIR, text("/log"), resp) == -EEXIST);
    REQUIRE(
        run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/log/a.txt", text("abc")), resp)
        == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/b.txt", text("b")), resp)
            == 0);

    REQUIRE(run(HOSTLINK_CMD_FS_LIST, cat(le16(0), text("/")), resp) == 0);
    auto root = parseList(resp);
    REQUIRE(root.size() == 2);
    REQUIRE(root["log"] == std::make_pair((uint8_t)FS_TYPE_DIR, (uint32_t)0));
    REQUIRE(root["b.txt"]
            == std::make_pair((uint8_t)FS_TYPE_FILE, (uint32_t)1));

    REQUIRE(run(HOSTLINK_CMD_FS_LIST, cat(le16(1), text("/")), resp) == 0);
    REQUIRE(parseList(resp).size() == 1);
    REQUIRE(run(HOSTLINK_CMD_FS_LIST, cat(le16(2), text("/")), resp) == 0);
    REQUIRE(resp.empty());

    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/log"), resp) == 0);
    REQUIRE(resp[0] == FS_TYPE_DIR);

    Bytes rename = cat(cat(text("/log/a.txt"), { 0 }), text("/c.txt"));
    REQUIRE(run(HOSTLINK_CMD_FS_RENAME, rename, resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(0, 10, "/c.txt"), resp) == 0);
    REQUIRE(resp == text("abc"));
    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/log/a.txt"), resp) == -ENOENT);

    REQUIRE(run(HOSTLINK_CMD_FS_REMOVE, text("/log"), resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_REMOVE, text("/log"), resp) == -ENOENT);
    REQUIRE(run(HOSTLINK_CMD_FS_MKDIR, text("/d"), resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/d/f", text("x")), resp)
            == 0);
    REQUIRE(run(HOSTLINK_CMD_FS_REMOVE, text("/d"), resp) == -ENOTEMPTY);
}

TEST_CASE("Host link FS lists more entries than a response holds",
          "[hostlink][fs]")
{
    Bytes resp;

    freshVolume();

    // 40 entries of 6 + 30 bytes: 1440 bytes, three responses
    std::map<std::string, std::pair<uint8_t, uint32_t>> want;
    for (int i = 0; i < 40; i++) {
        std::string name = "file_with_a_long_name_" + std::to_string(1000 + i);
        REQUIRE(name.size() == 26);
        name += ".txt";
        REQUIRE(
            run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/" + name, text("x")), resp)
            == 0);
        want[name] = { FS_TYPE_FILE, 1 };
    }

    std::map<std::string, std::pair<uint8_t, uint32_t>> got;
    int responses = 0;
    for (;;) {
        REQUIRE(
            run(HOSTLINK_CMD_FS_LIST, cat(le16(got.size()), text("/")), resp)
            == 0);
        REQUIRE(resp.size() <= HOSTLINK_FS_READ_MAX);
        if (resp.empty())
            break;
        auto part = parseList(resp);
        got.insert(part.begin(), part.end());
        responses++;
    }

    REQUIRE(got == want);
    REQUIRE(responses == 3);
}

TEST_CASE("Host link FS refuses bad requests", "[hostlink][fs]")
{
    Bytes resp;

    freshVolume();

    SECTION("paths")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, {}, resp) == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("relative"), resp) == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, cat(text("/a"), { 0 }), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_STAT,
                    text("/" + std::string(FS_PATH_MAX, 'a')), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_MKDIR,
                    text("/" + std::string(FS_NAME_MAX + 1, 'a')), resp)
                == -ENAMETOOLONG);
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/missing"), resp) == -ENOENT);
        REQUIRE(run(HOSTLINK_CMD_FS_LIST, cat(le16(0), text("/missing")), resp)
                == -ENOENT);
        REQUIRE(run(HOSTLINK_CMD_FS_LIST, le16(0), resp) == -EINVAL);
    }

    SECTION("read lengths")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/a", text("x")), resp)
                == 0);
        REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(0, 0, "/a"), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_READ,
                    readArg(0, HOSTLINK_FS_READ_MAX + 1, "/a"), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_READ, cat(le32(0), le16(1)), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_READ, readArg(0, 10, "/missing"), resp)
                == -ENOENT);
    }

    SECTION("write lengths")
    {
        Bytes big(HOSTLINK_FS_WRITE_MAX + 1);
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/a", big), resp)
                == -EINVAL);
        Bytes arg = writeArg(0, "/a", {});
        arg[4] = 10; // Path longer than the payload
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, arg, resp) == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, le32(0), resp) == -EINVAL);
    }

    SECTION("rename")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_RENAME, text("/a/b"), resp) == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_RENAME, cat(text("/a"), { 0 }), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_FS_RENAME,
                    cat(cat(text("/missing"), { 0 }), text("/b")), resp)
                == -ENOENT);
    }

    SECTION("unknown command")
    {
        REQUIRE(run(HOSTLINK_CMD_NVM_INFO, { 0 }, resp) == -ENOTSUP);
    }
}

TEST_CASE("Host link FS unmount lets the PC write the flash", "[hostlink][fs]")
{
    Bytes resp(HOSTLINK_FS_READ_MAX);
    size_t len;
    uint8_t erase[5] = { CONFIG_FLASH_FS_AREA, 0, 0, 0, 0 };
    uint8_t write[6] = { CONFIG_FLASH_FS_AREA, 0, 0, 0, 0, 0x00 };

    freshVolume();

    // Raw changes under a mounted volume are refused
    REQUIRE(hostlink_nvmCommand(HOSTLINK_CMD_NVM_ERASE, erase, sizeof(erase),
                                resp.data(), &len)
            == -EBUSY);
    REQUIRE(hostlink_nvmCommand(HOSTLINK_CMD_NVM_WRITE, write, sizeof(write),
                                resp.data(), &len)
            == -EBUSY);

    REQUIRE(run(HOSTLINK_CMD_FS_UNMOUNT, text("x"), resp) == -EINVAL);
    REQUIRE(run(HOSTLINK_CMD_FS_UNMOUNT, {}, resp) == 0);
    REQUIRE(!fs_isMounted());
    REQUIRE(run(HOSTLINK_CMD_FS_UNMOUNT, {}, resp) == -ENODEV);
    REQUIRE(run(HOSTLINK_CMD_FS_INFO, {}, resp) == -ENODEV);

    // Both superblock copies, blocks 0 and 1
    for (uint32_t block = 0; block < 2; block++) {
        putLe32(erase + 1, block * BLOCK_SIZE);
        REQUIRE(hostlink_nvmCommand(HOSTLINK_CMD_NVM_ERASE, erase,
                                    sizeof(erase), resp.data(), &len)
                == 0);
    }
    REQUIRE(fs_mount() == -ENODEV);
}

static Bytes pattern(const size_t size)
{
    Bytes data(size);
    for (size_t i = 0; i < size; i++)
        data[i] = (i * 13) ^ (i >> 5);
    return data;
}

static int writeChunk(const std::string &path, const Bytes &data,
                      const size_t pos)
{
    const size_t n = std::min<size_t>(HOSTLINK_FS_WRITE_MAX, data.size() - pos);
    const Bytes chunk(data.begin() + pos, data.begin() + pos + n);
    Bytes resp;
    return run(HOSTLINK_CMD_FS_WRITE, writeArg(pos, path, chunk), resp);
}

// Chunks from a place up to the end, as a PC sends them
static void writeFrom(const std::string &path, const Bytes &data, size_t pos,
                      const size_t end)
{
    for (; pos < end; pos += HOSTLINK_FS_WRITE_MAX)
        REQUIRE(writeChunk(path, data, pos) == 0);
}

// Read past the host link, which would close its file
static Bytes stored(const std::string &path)
{
    struct fsFile *file;
    struct fsInfo info;

    REQUIRE(fs_stat(path.c_str(), &info) == 0);
    Bytes data(info.size);
    REQUIRE(fs_open(&file, path.c_str(), FS_O_READ) == 0);
    REQUIRE(fs_read(file, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(file) == 0);
    return data;
}

TEST_CASE("Host link FS keeps the file open between chunks", "[hostlink][fs]")
{
    const Bytes data = pattern(8 * HOSTLINK_FS_WRITE_MAX);
    const size_t half = data.size() / 2;
    const Bytes firstHalf(data.begin(), data.begin() + half);
    Bytes resp;

    freshVolume();
    writeFrom("/a", data, 0, half);

    // Open: the volume cannot go away, the first chunk is there
    REQUIRE(stored("/a").size() == HOSTLINK_FS_WRITE_MAX);
    REQUIRE(fs_unmount() == -EBUSY);

    SECTION("a shorter chunk ends it")
    {
        REQUIRE(
            run(HOSTLINK_CMD_FS_WRITE, writeArg(half, "/a", text("end")), resp)
            == 0);
        REQUIRE(stored("/a") == cat(firstHalf, text("end")));
        REQUIRE(fs_unmount() == 0);
        REQUIRE(fs_mount() == 0);
    }

    SECTION("an empty chunk ends it")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(half, "/a", {}), resp)
                == 0);
        REQUIRE(stored("/a") == firstHalf);
    }

    SECTION("a quiet PC ends it, and may go on")
    {
        hostlink_fsPoll(getTick());
        REQUIRE(stored("/a").size() == HOSTLINK_FS_WRITE_MAX);
        hostlink_fsPoll(getTick() + HOSTLINK_FS_IDLE_MS);
        REQUIRE(stored("/a") == firstHalf);

        writeFrom("/a", data, half, data.size());
        hostlink_fsRelease();
        REQUIRE(stored("/a") == data);
    }

    SECTION("other commands see all of it")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/a"), resp) == 0);
        REQUIRE(getLe32(resp.data() + 1) == half);

        writeFrom("/a", data, half, data.size());
        const Bytes rename = cat(cat(text("/a"), { 0 }), text("/b"));
        REQUIRE(run(HOSTLINK_CMD_FS_RENAME, rename, resp) == 0);
        REQUIRE(stored("/b") == data);
    }

    SECTION("unmount and format close it")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_UNMOUNT, {}, resp) == 0);
        REQUIRE(fs_mount() == 0);
        REQUIRE(stored("/a") == firstHalf);
        REQUIRE(run(HOSTLINK_CMD_FS_FORMAT, formatArg(), resp) == 0);
    }

    SECTION("a repeated or lost chunk is refused, nothing is lost")
    {
        REQUIRE(writeChunk("/a", data, half - HOSTLINK_FS_WRITE_MAX)
                == -EINVAL);
        REQUIRE(stored("/a") == firstHalf);
        REQUIRE(writeChunk("/a", data, half) == 0);
        REQUIRE(writeChunk("/a", data, half + (2 * HOSTLINK_FS_WRITE_MAX))
                == -EINVAL);
        writeFrom("/a", data, half + HOSTLINK_FS_WRITE_MAX, data.size());
        hostlink_fsRelease();
        REQUIRE(stored("/a") == data);
    }

    SECTION("another file between two chunks")
    {
        writeFrom("/b", data, 0, half);
        REQUIRE(stored("/a") == firstHalf);
        writeFrom("/a", data, half, data.size());
        REQUIRE(stored("/b") == firstHalf);
        hostlink_fsRelease();
        REQUIRE(stored("/a") == data);
    }

    SECTION("a new start")
    {
        REQUIRE(run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/a", text("new")), resp)
                == 0);
        REQUIRE(stored("/a") == text("new"));
    }

    SECTION("the file is removed under it")
    {
        REQUIRE(fs_remove("/a") == 0);
        writeChunk("/a", data, half);
        hostlink_fsRelease();
        REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/a"), resp) == -ENOENT);
        REQUIRE(fs_unmount() == 0);
        REQUIRE(fs_mount() == 0);
    }

    // Closed in every case
    hostlink_fsRelease();
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
}

TEST_CASE("Host link FS a power cut leaves what was stored", "[hostlink][fs]")
{
    const Bytes data = pattern(40 * HOSTLINK_FS_WRITE_MAX);
    Bytes resp;

    freshVolume();
    REQUIRE(
        run(HOSTLINK_CMD_FS_WRITE, writeArg(0, "/other", text("kept")), resp)
        == 0);
    writeFrom("/a", data, 0, data.size());

    // The flash takes nothing more: the file is never closed
    flashFails = true;
    hostlink_fsRelease();
    fs_unmount();
    flashFails = false;
    REQUIRE(fs_mount() == 0);

    const Bytes left = stored("/a");
    REQUIRE(left.size() == HOSTLINK_FS_WRITE_MAX);
    REQUIRE(std::equal(left.begin(), left.end(), data.begin()));
    REQUIRE(stored("/other") == text("kept"));

    // Told once, by the next command on files: a rename does not go on
    const Bytes rename = cat(cat(text("/a"), { 0 }), text("/other"));
    REQUIRE(run(HOSTLINK_CMD_FS_RENAME, rename, resp) == -EIO);
    REQUIRE(stored("/other") == text("kept"));
    REQUIRE(run(HOSTLINK_CMD_FS_STAT, text("/a"), resp) == 0);

    // The volume still works
    writeFrom("/a", data, 0, data.size());
    REQUIRE(run(HOSTLINK_CMD_FS_RENAME, rename, resp) == 0);
    REQUIRE(stored("/other") == data);
}

TEST_CASE("Host link FS flash operations of a file of 64 KB", "[hostlink][fs]")
{
    const Bytes data = pattern(65536);

    // A file closed after each chunk, as before
    freshVolume();
    flashCount = {};
    for (size_t pos = 0; pos < data.size(); pos += HOSTLINK_FS_WRITE_MAX) {
        REQUIRE(writeChunk("/a", data, pos) == 0);
        hostlink_fsRelease();
    }
    const struct FlashCount each = flashCount;
    REQUIRE(stored("/a") == data);

    freshVolume();
    flashCount = {};
    writeFrom("/a", data, 0, data.size());
    hostlink_fsRelease();
    const struct FlashCount once = flashCount;
    REQUIRE(stored("/a") == data);

    WARN("closed after each chunk: "
         << each.reads << " reads, " << each.writes << " writes, "
         << each.erases << " erases; kept open: " << once.reads << ", "
         << once.writes << ", " << once.erases);
    REQUIRE((once.erases * 5) < each.erases);
    REQUIRE((once.writes * 5) < each.writes);
    REQUIRE((once.reads * 5) < each.reads);
}

/*
 * Upload a file as the PC does, until a chunk is refused.
 */
static int upload(const std::string &path, const Bytes &data)
{
    int ret = 0;

    for (size_t at = 0; (at < data.size()) && (ret == 0);
         at += HOSTLINK_FS_WRITE_MAX) {
        const size_t end = std::min(data.size(), at + HOSTLINK_FS_WRITE_MAX);
        Bytes resp;
        ret = run(HOSTLINK_CMD_FS_WRITE,
                  writeArg(at, path,
                           Bytes(data.begin() + at, data.begin() + end)),
                  resp);
    }

    return ret;
}

TEST_CASE("The file system goes on after a program that failed",
          "[hostlink][fs]")
{
    const Bytes kept(700, 0x11);
    const Bytes data(3000, 0x22);
    bool failed = true;

    // Each program of the upload in turn
    for (size_t n = 1; failed; n++) {
        Bytes resp;

        CAPTURE(n);
        freshVolume();
        REQUIRE(upload("/kept", kept) == 0);

        failAfter = n;
        const int ret = upload("/new", data);
        failed = (failAfter == 0);
        failAfter = 0;
        REQUIRE((failed || (ret == 0)));

        // The error of a file closed late comes with the next command
        run(HOSTLINK_CMD_FS_INFO, {}, resp);
        REQUIRE(stored("/kept") == kept);
        REQUIRE(upload("/new", data) == 0);
        REQUIRE(stored("/new") == data);
    }
}

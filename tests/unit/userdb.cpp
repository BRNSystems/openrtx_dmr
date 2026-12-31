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
#include <string>
#include <vector>

extern "C" {
#include "core/crc.h"
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/userdb.h"

/*
 * The database on the Linux NVM table: the volume on the emulated external
 * flash, in a fresh directory. Files are built here as rtxctl.py builds
 * them.
 */
static constexpr size_t HEADER_SIZE = 16;
static constexpr size_t RECORD_SIZE = 24;

static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/userdb_test_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    opened = true;
}

static void freshVolume()
{
    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static void put16(std::vector<uint8_t> &out, const uint16_t v)
{
    out.push_back(v & 0xFF);
    out.push_back(v >> 8);
}

static void put32(std::vector<uint8_t> &out, const uint32_t v)
{
    put16(out, v & 0xFFFF);
    put16(out, v >> 16);
}

static void putText(std::vector<uint8_t> &out, const char *text,
                    const size_t size)
{
    const size_t len = strlen(text);

    for (size_t i = 0; i < size; i++)
        out.push_back((i < len) ? text[i] : 0);
}

struct user {
    uint32_t id;
    const char *call;
    const char *name;
};

static std::vector<uint8_t> database(const std::vector<user> &users,
                                     const uint16_t recordSize = RECORD_SIZE)
{
    std::vector<uint8_t> out;

    put32(out, 0x4244554F);
    put16(out, 1);
    put16(out, recordSize);
    put32(out, users.size());
    put16(out, crc_ccitt(out.data(), out.size()));
    put16(out, 0);
    for (const user &u : users) {
        out.push_back(u.id & 0xFF);
        out.push_back((u.id >> 8) & 0xFF);
        out.push_back((u.id >> 16) & 0xFF);
        putText(out, u.call, 8);
        putText(out, u.name, 13);
        for (size_t i = RECORD_SIZE; i < recordSize; i++)
            out.push_back(0xEE);
    }

    return out;
}

// Replaced through a rename, as rtxctl.py put does
static void install(const std::vector<uint8_t> &data)
{
    struct fsFile *f;

    int ret = fs_mkdir("/db");
    REQUIRE(((ret == 0) || (ret == -EEXIST)));
    REQUIRE(fs_open(&f, "/db/users.bin~", FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC)
            == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
    REQUIRE(fs_rename("/db/users.bin~", USERDB_PATH) == 0);
}

static std::vector<user> manyUsers()
{
    std::vector<user> users;

    for (uint32_t i = 0; i < 1000; i++)
        users.push_back({ 2300000 + (3 * i), "OM1ABC", "Name" });
    users.push_back({ 0xFFFFFF, "LAST", "Last" });
    return users;
}

TEST_CASE("User database: lookups", "[userdb][fs]")
{
    freshVolume();

    std::vector<user> users = manyUsers();
    users[0] = { 2300000, "OM0AAA", "Anna" };
    users[500] = { 2301500, "DL1ABCDE", "Maximilianus" };
    users[501] = { 2301503, "K1ABC", "Thirteen_char" };
    install(database(users));

    struct userdbEntry e;
    REQUIRE(userdb_lookup(2300000, &e) == 0);
    REQUIRE(e.id == 2300000);
    REQUIRE(std::string(e.callsign) == "OM0AAA");
    REQUIRE(std::string(e.name) == "Anna");

    // Full fields come back NUL terminated
    REQUIRE(userdb_lookup(2301500, &e) == 0);
    REQUIRE(std::string(e.callsign) == "DL1ABCDE");
    REQUIRE(std::string(e.name) == "Maximilianus");
    REQUIRE(userdb_lookup(2301503, &e) == 0);
    REQUIRE(std::string(e.name) == "Thirteen_char");

    REQUIRE(userdb_lookup(0xFFFFFF, &e) == 0);
    REQUIRE(std::string(e.callsign) == "LAST");

    REQUIRE(userdb_lookup(2300001, &e) == -ENOENT);
    REQUIRE(userdb_lookup(1, &e) == -ENOENT);
    REQUIRE(userdb_lookup(0, &e) == -ENOENT);
    REQUIRE(userdb_lookup(0x1000000, &e) == -ENOENT);
}

TEST_CASE("User database: larger records keep the fields first", "[userdb][fs]")
{
    freshVolume();

    install(database(manyUsers(), 32));
    struct userdbEntry e;
    REQUIRE(userdb_lookup(2300003, &e) == 0);
    REQUIRE(std::string(e.callsign) == "OM1ABC");
}

TEST_CASE("User database: missing or damaged", "[userdb][fs]")
{
    struct userdbEntry e;

    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(userdb_lookup(2300000, &e) == -ENODEV);

    freshVolume();
    REQUIRE(userdb_lookup(2300000, &e) == -ENODEV);

    std::vector<uint8_t> good = database(manyUsers());

    SECTION("another magic")
    {
        good[0] ^= 1;
    }
    SECTION("header CRC")
    {
        good[8] ^= 1;
    }
    SECTION("record size too small")
    {
        good = database(manyUsers(), 20);
    }
    SECTION("cut short")
    {
        good.pop_back();
    }
    SECTION("too short for a header")
    {
        good.resize(10);
    }

    install(good);
    REQUIRE(userdb_lookup(2300000, &e) == -EIO);
}

TEST_CASE("User database: a new file is read again", "[userdb][fs]")
{
    freshVolume();

    install(database({ { 2310000, "OLD", "Old" } }));
    struct userdbEntry e;
    REQUIRE(userdb_lookup(2310000, &e) == 0);
    REQUIRE(std::string(e.callsign) == "OLD");

    REQUIRE(userdb_lookup(2310000, &e) == 0);

    install(database({ { 2310000, "NEW", "New" } }));
    REQUIRE(userdb_lookup(2310000, &e) == 0);
    REQUIRE(std::string(e.callsign) == "NEW");

    REQUIRE(fs_remove(USERDB_PATH) == 0);
    REQUIRE(userdb_lookup(2310000, &e) == -ENODEV);
}

TEST_CASE("User database: ID of a callsign", "[userdb][fs]")
{
    uint32_t id = 0;

    freshVolume();
    REQUIRE(userdb_findCallsign("OK1AAA", &id) == -ENODEV);

    // More than one block, and a record larger than ours
    std::vector<user> users;
    for (uint32_t i = 0; i < 200; i++)
        users.push_back({ 2300000 + i, "OK2XYZ", "Filler" });
    users.push_back({ 2310000, "OK1AAA", "Last" });
    users.insert(users.begin(), { 100, "OM8LONG1", "First" });

    for (const uint16_t size : { RECORD_SIZE, RECORD_SIZE + 6 }) {
        install(database(users, size));
        REQUIRE(userdb_findCallsign("ok1aaa", &id) == 0);
        REQUIRE(id == 2310000);
        REQUIRE(userdb_findCallsign("OM8LONG1", &id) == 0);
        REQUIRE(id == 100);
        REQUIRE(userdb_findCallsign("OK2XYZ", &id) == -EEXIST);
        REQUIRE(userdb_findCallsign("OK1AA", &id) == -ENOENT);
    }
}

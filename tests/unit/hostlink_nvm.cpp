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

#include "core/hostlink.h"
#include "core/hostlink_nvm.h"
#include "core/utils.h"
#include "interfaces/nvmem.h"

/*
 * The commands run on the NVM table of the Linux target: a 2 kB area in a
 * file, writable, with no erase, and a 16 MiB file behaving as NOR flash. The
 * files go in a fresh directory, never in the emulator's own state.
 */
static constexpr size_t AREA_SIZE = 2048;
static constexpr uint8_t FLASH_AREA = 1;
static constexpr size_t FLASH_SIZE = 16 * 1024 * 1024;
static constexpr size_t FLASH_SECTOR = 4096;

static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/hostlink_nvm_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    setenv("XDG_STATE_HOME", dir, 1);
    nvm_init();
    opened = true;
}

static int run(const uint8_t cmd, const std::vector<uint8_t> &arg,
               std::vector<uint8_t> &resp)
{
    size_t len = 0;

    resp.assign(HOSTLINK_NVM_READ_MAX, 0);
    int ret = hostlink_nvmCommand(cmd, arg.data(), arg.size(), resp.data(),
                                  &len);
    resp.resize(len);

    return ret;
}

static std::vector<uint8_t> areaArg(const uint8_t area, const uint32_t offset)
{
    std::vector<uint8_t> arg(5);

    arg[0] = area;
    putLe32(arg.data() + 1, offset);

    return arg;
}

static std::vector<uint8_t> readArg(const uint32_t offset, const uint16_t count)
{
    std::vector<uint8_t> arg = areaArg(0, offset);

    arg.push_back(count & 0xFF);
    arg.push_back(count >> 8);

    return arg;
}

TEST_CASE("Host link NVM info lists the areas", "[hostlink][nvm]")
{
    std::vector<uint8_t> resp;

    openNvm();

    REQUIRE(run(HOSTLINK_CMD_NVM_INFO, { 0 }, resp) == 0);
    REQUIRE(resp.size() > 9);
    REQUIRE(getLe32(resp.data()) == AREA_SIZE);
    REQUIRE(resp[8] == HOSTLINK_NVM_WRITE);
    REQUIRE(std::string(resp.begin() + 9, resp.end())
            == "Device state NVM area");

    REQUIRE(run(HOSTLINK_CMD_NVM_INFO, { FLASH_AREA }, resp) == 0);
    REQUIRE(getLe32(resp.data()) == FLASH_SIZE);
    REQUIRE(getLe32(resp.data() + 4) == FLASH_SECTOR);
    REQUIRE(resp[8] == (HOSTLINK_NVM_WRITE | HOSTLINK_NVM_ERASE));
    REQUIRE(std::string(resp.begin() + 9, resp.end()) == "External flash");

    REQUIRE(run(HOSTLINK_CMD_NVM_INFO, { 2 }, resp) == -ENOENT);
    REQUIRE(run(HOSTLINK_CMD_NVM_INFO, {}, resp) == -EINVAL);
}

TEST_CASE("Host link NVM write and read back", "[hostlink][nvm]")
{
    std::vector<uint8_t> resp;

    openNvm();

    std::vector<uint8_t> data(HOSTLINK_NVM_WRITE_MAX);
    for (size_t i = 0; i < data.size(); i++)
        data[i] = i * 7;

    std::vector<uint8_t> arg = areaArg(0, 512);
    arg.insert(arg.end(), data.begin(), data.end());
    REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, arg, resp) == 0);

    REQUIRE(run(HOSTLINK_CMD_NVM_READ, readArg(512, data.size()), resp) == 0);
    REQUIRE(resp == data);

    // The last bytes of the area, and one past them
    REQUIRE(run(HOSTLINK_CMD_NVM_READ, readArg(AREA_SIZE - 16, 16), resp) == 0);
    REQUIRE(resp.size() == 16);
    REQUIRE(run(HOSTLINK_CMD_NVM_READ, readArg(AREA_SIZE - 16, 17), resp)
            == -EINVAL);
}

TEST_CASE("Host link NVM refuses bad requests", "[hostlink][nvm]")
{
    std::vector<uint8_t> resp;

    openNvm();

    SECTION("read lengths")
    {
        REQUIRE(run(HOSTLINK_CMD_NVM_READ, readArg(0, 0), resp) == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_NVM_READ,
                    readArg(0, HOSTLINK_NVM_READ_MAX + 1), resp)
                == -EINVAL);
        REQUIRE(run(HOSTLINK_CMD_NVM_READ, areaArg(0, 0), resp) == -EINVAL);
    }

    SECTION("write lengths")
    {
        REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, areaArg(0, 0), resp) == -EINVAL);

        std::vector<uint8_t> arg = areaArg(0, 0);
        arg.resize(arg.size() + HOSTLINK_NVM_WRITE_MAX + 1);
        REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, arg, resp) == -EINVAL);
    }

    SECTION("no such area")
    {
        std::vector<uint8_t> arg = areaArg(2, 0);
        REQUIRE(run(HOSTLINK_CMD_NVM_ERASE, arg, resp) == -ENOENT);
        arg.push_back(0);
        REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, arg, resp) == -ENOENT);
    }

    SECTION("an area without erase")
    {
        REQUIRE(run(HOSTLINK_CMD_NVM_ERASE, areaArg(0, 0), resp) == -ENOTSUP);
    }
}

TEST_CASE("Host link NVM on the emulated NOR flash", "[hostlink][nvm]")
{
    std::vector<uint8_t> resp;

    openNvm();

    std::vector<uint8_t> arg = areaArg(FLASH_AREA, FLASH_SECTOR);
    REQUIRE(run(HOSTLINK_CMD_NVM_ERASE, arg, resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_NVM_ERASE, areaArg(FLASH_AREA, 1), resp)
            == -EINVAL);

    std::vector<uint8_t> rd = areaArg(FLASH_AREA, FLASH_SECTOR);
    rd.push_back(4);
    rd.push_back(0);
    REQUIRE(run(HOSTLINK_CMD_NVM_READ, rd, resp) == 0);
    REQUIRE(resp == std::vector<uint8_t>({ 0xFF, 0xFF, 0xFF, 0xFF }));

    // A write only clears bits
    arg.insert(arg.end(), { 0x0F, 0xF0, 0x55, 0xFF });
    REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, arg, resp) == 0);
    arg = areaArg(FLASH_AREA, FLASH_SECTOR);
    arg.insert(arg.end(), { 0xF0, 0xFF, 0xFF, 0xAA });
    REQUIRE(run(HOSTLINK_CMD_NVM_WRITE, arg, resp) == 0);
    REQUIRE(run(HOSTLINK_CMD_NVM_READ, rd, resp) == 0);
    REQUIRE(resp == std::vector<uint8_t>({ 0x00, 0xF0, 0x55, 0xAA }));

    REQUIRE(run(HOSTLINK_CMD_NVM_ERASE, areaArg(FLASH_AREA, FLASH_SECTOR), resp)
            == 0);
    REQUIRE(run(HOSTLINK_CMD_NVM_READ, rd, resp) == 0);
    REQUIRE(resp == std::vector<uint8_t>({ 0xFF, 0xFF, 0xFF, 0xFF }));
}

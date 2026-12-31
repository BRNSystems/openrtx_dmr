/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <pthread.h>

extern "C" {
#include "drivers/NVM/W25Qx.h"
}

static int transfer(const struct spiDevice *, const void *, void *rx,
                    const size_t size)
{
    if (rx != nullptr)
        memset(rx, 0, size);
    return 0;
}

static void setPin(const struct gpioDev *, const uint8_t)
{
}

TEST_CASE("W25Qx security register reads respect boundaries", "[nvm]")
{
    const struct spiDevice spi = { transfer, nullptr, nullptr };
    const struct gpioApi gpioOps = { nullptr, setPin, setPin, nullptr };
    const struct gpioDev gpio = { &gpioOps, nullptr };
    const struct W25QxCfg cfg = { &spi, { &gpio, 0 } };
    const struct nvmDevice dev = { &cfg, &W25Qx_secReg_ops,
                                   &W25Qx_secReg_info };
    uint8_t data[256] = {};

    REQUIRE(dev.ops->read(&dev, 0x1000, data, sizeof(data)) == 0);
    REQUIRE(dev.ops->read(&dev, 0x20FF, data, 1) == 0);
    REQUIRE(dev.ops->read(&dev, 0x30FE, data, 2) == 0);
    REQUIRE(dev.ops->read(&dev, 0x10FF, data, 2) == -EINVAL);
    REQUIRE(dev.ops->read(&dev, 0x1100, data, 1) == -EINVAL);
}

static pthread_mutex_t busMutex = PTHREAD_MUTEX_INITIALIZER;
static bool selected;
static size_t selections;
static size_t unlocked; ///< Accesses to a bus nobody holds.

static void checkHeld()
{
    if (pthread_mutex_trylock(&busMutex) == 0) {
        pthread_mutex_unlock(&busMutex);
        unlocked++;
    }
}

static int lockedTransfer(const struct spiDevice *, const void *, void *rx,
                          const size_t size)
{
    checkHeld();
    REQUIRE(selected);
    if (rx != nullptr)
        memset(rx, 0, size);
    return 0;
}

static void deselect(const struct gpioDev *, const uint8_t)
{
    if (selected)
        checkHeld();
    selected = false;
}

static void select(const struct gpioDev *, const uint8_t)
{
    checkHeld();
    REQUIRE_FALSE(selected);
    selected = true;
    selections++;
}

TEST_CASE("W25Qx holds the bus in every command and frees it", "[nvm]")
{
    const struct spiDevice spi = { lockedTransfer, nullptr, &busMutex };
    const struct gpioApi gpioOps = { nullptr, deselect, select, nullptr };
    const struct gpioDev gpio = { &gpioOps, nullptr };
    const struct W25QxCfg cfg = { &spi, { &gpio, 0 } };
    const struct nvmDevice flash = { &cfg, &W25Qx_ops, &W25Qx_info };
    const struct nvmDevice secReg = { &cfg, &W25Qx_secReg_ops,
                                      &W25Qx_secReg_info };
    uint8_t data[300] = {};
    selections = 0;
    unlocked = 0;

    SECTION("read")
    {
        REQUIRE(flash.ops->read(&flash, 0x1000, data, sizeof(data)) == 0);
    }
    SECTION("read a security register")
    {
        REQUIRE(secReg.ops->read(&secReg, 0x1000, data, 16) == 0);
    }
    SECTION("write over a page boundary")
    {
        REQUIRE(flash.ops->write(&flash, 0x10F0, data, sizeof(data)) == 0);
    }
    SECTION("erase")
    {
        REQUIRE(flash.ops->erase(&flash, 0x1000, 0x2000) == 0);
    }
    SECTION("sleep and wake up")
    {
        W25Qx_sleep(&flash);
        W25Qx_wakeup(&flash);
    }

    REQUIRE(selections > 0);
    REQUIRE(unlocked == 0);
    REQUIRE_FALSE(selected);
    REQUIRE(pthread_mutex_trylock(&busMutex) == 0);
    pthread_mutex_unlock(&busMutex);
}

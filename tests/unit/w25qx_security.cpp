/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>

#include "drivers/NVM/W25Qx.h"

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

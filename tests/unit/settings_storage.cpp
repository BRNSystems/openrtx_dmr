/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>

extern "C" {
#include "interfaces/nvmem.h"
#include "core/nvmem_device.h"
#include "drivers/NVM/eeep.h"
#include "drivers/NVM/block_flags.h"
}

/*
 * RAM-backed NOR flash with the geometry of the CS7000 EEEP partition: 16 kB
 * in 4 kB erase sectors. A write can only clear bits; an attempt to set one is
 * counted, since on a real flash it would silently not happen. Accesses past
 * the end are counted too and refused. The callbacks run under C code, so
 * they count rather than REQUIRE.
 */
static constexpr size_t FLASH_SIZE = 16384;
static constexpr size_t SECTOR_SIZE = 4096;

// Same bounds as nvmem_CS7000.c
static constexpr uint16_t VFO_ADDR = 0x0001;
static constexpr uint16_t SETTINGS_ADDR = 0x0002;
static constexpr size_t SETTINGS_MAX = 4 * EEEP_RECORD_MAX;
static constexpr size_t VFO_SIZE = 100;

static std::array<uint8_t, FLASH_SIZE> flash;
static size_t bitsSet;
static size_t outOfRange;

static int ramRead(const struct nvmDevice *dev, uint32_t address, void *data,
                   size_t len)
{
    (void)dev;
    if ((address + len) > FLASH_SIZE) {
        outOfRange += 1;
        return -EINVAL;
    }

    memcpy(data, flash.data() + address, len);
    return 0;
}

static int ramWrite(const struct nvmDevice *dev, uint32_t address,
                    const void *data, size_t len)
{
    (void)dev;
    if ((address + len) > FLASH_SIZE) {
        outOfRange += 1;
        return -EINVAL;
    }

    const uint8_t *src = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; i++) {
        if ((src[i] & ~flash[address + i]) != 0)
            bitsSet += 1;

        flash[address + i] &= src[i];
    }

    return 0;
}

static int ramErase(const struct nvmDevice *dev, uint32_t address, size_t size)
{
    (void)dev;
    if ((address + size) > FLASH_SIZE) {
        outOfRange += 1;
        return -EINVAL;
    }

    memset(flash.data() + address, 0xFF, size);
    return 0;
}

static const struct nvmOps ramOps = {
    ramRead,
    ramWrite,
    ramErase,
    nullptr,
};

static const struct nvmInfo ramInfo = {
    1,
    SECTOR_SIZE,
    100000,
    NVM_FLASH | NVM_WRITE | NVM_ERASE,
};

static const struct nvmDevice ramDev = {
    nullptr,
    &ramOps,
    &ramInfo,
};

static const struct nvmPartition ramPartitions[] = {
    { 0, FLASH_SIZE },
};

static const struct nvmDescriptor ramArea[] = {
    { "RAM flash", &ramDev, 0, FLASH_SIZE, 1, ramPartitions },
};

const struct nvmTable nvmTab = {
    ramArea,
    1,
};

static struct eeepData eeepPriv;
static const struct nvmDevice eeep = {
    &eeepPriv,
    &eeep_ops,
    &eeep_info,
};

static void freshFlash()
{
    flash.fill(0x00);
    bitsSet = 0;
    outOfRange = 0;
    REQUIRE(eeep_init(&eeep, 0, 0) == 0);
    bitsSet = 0;
}

static void fillPattern(uint8_t *buf, size_t len, uint32_t seed)
{
    for (size_t i = 0; i < len; i++)
        buf[i] = static_cast<uint8_t>((seed * 31) + (i * 7) + (i >> 8));
}

TEST_CASE("EEEP object round trip across records", "[nvm][eeep]")
{
    freshFlash();

    SECTION("settings_t")
    {
        std::array<uint8_t, sizeof(settings_t)> in, out;
        fillPattern(in.data(), in.size(), 1);

        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, in.data(), in.size())
                == 0);
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == 0);
        REQUIRE(in == out);
    }

    SECTION("largest settings, exact multiple of a record")
    {
        std::array<uint8_t, SETTINGS_MAX> in, out;
        fillPattern(in.data(), in.size(), 2);

        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, in.data(), in.size())
                == 0);
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == 0);
        REQUIRE(in == out);
    }

    REQUIRE(bitsSet == 0);
    REQUIRE(outOfRange == 0);
}

TEST_CASE("EEEP object survives page swaps and reboots", "[nvm][eeep]")
{
    freshFlash();

    std::array<uint8_t, SETTINGS_MAX> settings, out;
    std::array<uint8_t, VFO_SIZE> vfo, vfoOut;

    // Each save is about 1.1 kB, so 300 saves wrap the 16 kB partition
    // several times over.
    for (uint32_t i = 0; i < 300; i++) {
        fillPattern(settings.data(), settings.size(), i);
        fillPattern(vfo.data(), vfo.size(), i + 1000);

        REQUIRE(nvm_devWrite(&eeep, VFO_ADDR, vfo.data(), vfo.size()) == 0);
        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, settings.data(),
                                 settings.size())
                == 0);

        if ((i % 7) == 0)
            REQUIRE(eeep_init(&eeep, 0, 0) == 0);

        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == 0);
        REQUIRE(out == settings);
        REQUIRE(nvm_devRead(&eeep, VFO_ADDR, vfoOut.data(), vfoOut.size())
                == 0);
        REQUIRE(vfoOut == vfo);
    }

    REQUIRE(bitsSet == 0);
    REQUIRE(outOfRange == 0);
}

TEST_CASE("EEEP object missing, short or corrupted is rejected", "[nvm][eeep]")
{
    freshFlash();

    std::array<uint8_t, sizeof(settings_t)> in, out;
    fillPattern(in.data(), in.size(), 3);

    SECTION("never written")
    {
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == -ENOENT);
    }

    SECTION("legacy plain record at the header address")
    {
        // Firmware with a settings_t smaller than one record stored it as is
        REQUIRE(nvm_devWrite(&eeep, SETTINGS_ADDR, in.data(), 200) == 0);
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == -EBADMSG);

        // The next save replaces it
        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, in.data(), in.size())
                == 0);
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == 0);
        REQUIRE(in == out);
    }

    SECTION("settings_t changed size")
    {
        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, in.data(), in.size())
                == 0);
        REQUIRE(
            eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size() - 1)
            == -EBADMSG);
    }

    SECTION("data record replaced, header not rewritten")
    {
        // As left by a save interrupted before its header
        REQUIRE(eeep_writeObject(&eeep, SETTINGS_ADDR, in.data(), in.size())
                == 0);

        std::array<uint8_t, EEEP_RECORD_MAX> other;
        fillPattern(other.data(), other.size(), 4);
        REQUIRE(
            nvm_devWrite(&eeep, SETTINGS_ADDR + 1, other.data(), other.size())
            == 0);
        REQUIRE(eeep_readObject(&eeep, SETTINGS_ADDR, out.data(), out.size())
                == -EBADMSG);
    }

    REQUIRE(bitsSet == 0);
    REQUIRE(outOfRange == 0);
}

TEST_CASE("EEEP record size bounds", "[nvm][eeep]")
{
    freshFlash();

    std::array<uint8_t, EEEP_RECORD_MAX + 1> buf;
    buf.fill(0x5A);

    REQUIRE(nvm_devWrite(&eeep, VFO_ADDR, buf.data(), EEEP_RECORD_MAX) == 0);
    REQUIRE(nvm_devWrite(&eeep, VFO_ADDR, buf.data(), buf.size()) == -EINVAL);
    REQUIRE(nvm_devRead(&eeep, VFO_ADDR, buf.data(), buf.size()) == -EINVAL);
}

TEST_CASE("Block flags count the used blocks", "[nvm][flags]")
{
    static constexpr size_t WORDS = 32;

    // One word more than passed in, cleared: it is counted if ever read
    std::array<uint32_t, WORDS + 1> flags;

    auto useBlocks = [&](size_t used) {
        flags.fill(0xFFFFFFFF);
        flags[WORDS] = 0;
        for (size_t i = 0; i < used; i++)
            flags[i / BLOCK_FLAGS_PER_WORD] &= ~(1U << (i % 32));
    };

    for (size_t used : { 0, 1, 2, 31, 32, 33, 64, 500, 1023 }) {
        useBlocks(used);
        REQUIRE(blockFlags_count(flags.data(), WORDS) == used);
    }

    // Every flag cleared: the count stops at the end of the array
    useBlocks(WORDS * BLOCK_FLAGS_PER_WORD);
    REQUIRE(blockFlags_count(flags.data(), WORDS)
            == (WORDS * BLOCK_FLAGS_PER_WORD));
}

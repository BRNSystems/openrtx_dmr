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
#include <vector>

extern "C" {
#include "core/cps.h"
#include "core/crc.h"
#include "core/state.h"
#include "interfaces/nvmem.h"
}
#include "core/fs.h"
#include "core/config_file.h"
#include "core/settings_file.h"
#include "drivers/NVM/posix_file.h"

/*
 * The settings file on the Linux NVM table: the volume on the emulated
 * external flash, the stand-in for the MCU settings sector in state.bin,
 * both in a fresh directory.
 */
static constexpr size_t HEADER_SIZE = 16;

static void openNvm()
{
    static bool opened = false;

    if (opened)
        return;

    char dir[] = "/tmp/settings_file_test_XXXXXX";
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

static std::vector<uint8_t> readFile(const char *path)
{
    struct fsFile *f;
    std::vector<uint8_t> data;
    uint8_t buf[128];
    int n;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        data.insert(data.end(), buf, buf + n);
    REQUIRE(fs_close(f) == 0);

    return data;
}

static void writeFile(const char *path, const std::vector<uint8_t> &data)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

static bool exists(const char *path)
{
    struct fsInfo info;

    return fs_stat(path, &info) == 0;
}

static settings_t someSettings(const uint32_t dmrId)
{
    settings_t s = default_settings;

    s.dmr_id = dmrId;
    s.brightness = 42;
    return s;
}

static channel_t someChannel(const uint32_t rx)
{
    channel_t c = cps_getDefaultChannel();

    c.rx_frequency = rx;
    return c;
}

static bool same(const settings_t &a, const settings_t &b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

static bool same(const channel_t &a, const channel_t &b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

TEST_CASE("Settings file: CRC over several blocks", "[settings][fs]")
{
    const uint8_t data[] = "123456789";

    // CRC-16/XMODEM check value
    REQUIRE(crc_ccitt(data, 9) == 0x31C3);
    REQUIRE(crc_ccittUpdate(crc_ccitt(data, 4), data + 4, 5) == 0x31C3);
}

TEST_CASE("Settings file: no volume", "[settings][fs]")
{
    openNvm();
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);

    settings_t s = default_settings;
    channel_t c = cps_getDefaultChannel();
    REQUIRE(settingsFile_load(&s, &c) == -ENODEV);
    REQUIRE(settingsFile_save(&s, &c) == -ENODEV);
}

TEST_CASE("Settings file: round trip and missing file", "[settings][fs]")
{
    freshVolume();

    settings_t s = default_settings;
    channel_t c = cps_getDefaultChannel();
    REQUIRE(settingsFile_load(&s, &c) == -ENOENT);
    REQUIRE(same(s, default_settings));

    const settings_t saved = someSettings(2310001);
    const channel_t vfo = someChannel(433500000);
    REQUIRE(settingsFile_save(&saved, &vfo) == 0);
    REQUIRE_FALSE(exists(SETTINGS_FILE_TMP_PATH));

    std::vector<uint8_t> file = readFile(SETTINGS_FILE_PATH);
    REQUIRE(file.size() == HEADER_SIZE + sizeof(saved) + sizeof(vfo));
    REQUIRE(memcmp(file.data(), "OSTF", 4) == 0);

    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
    REQUIRE(settingsFile_load(&s, &c) == 0);
    REQUIRE(same(s, saved));
    REQUIRE(same(c, vfo));

    // A second save replaces the first
    const settings_t again = someSettings(2310002);
    REQUIRE(settingsFile_save(&again, &vfo) == 0);
    REQUIRE(settingsFile_load(&s, &c) == 0);
    REQUIRE(s.dmr_id == 2310002);
}

TEST_CASE("Settings file: a damaged file is kept aside", "[settings][fs]")
{
    freshVolume();

    const settings_t saved = someSettings(2310003);
    const channel_t vfo = someChannel(145500000);
    REQUIRE(settingsFile_save(&saved, &vfo) == 0);
    std::vector<uint8_t> good = readFile(SETTINGS_FILE_PATH);

    SECTION("a payload byte changed")
    {
        std::vector<uint8_t> bad = good;
        bad[HEADER_SIZE + 3] ^= 0x01;
        writeFile(SETTINGS_FILE_PATH, bad);
    }
    SECTION("cut short")
    {
        std::vector<uint8_t> bad(good.begin(), good.end() - 1);
        writeFile(SETTINGS_FILE_PATH, bad);
    }
    SECTION("another magic")
    {
        std::vector<uint8_t> bad = good;
        bad[0] = 'X';
        writeFile(SETTINGS_FILE_PATH, bad);
    }
    SECTION("a size too large")
    {
        std::vector<uint8_t> bad = good;
        bad[7] = 0xFF;
        writeFile(SETTINGS_FILE_PATH, bad);
    }

    const std::vector<uint8_t> damaged = readFile(SETTINGS_FILE_PATH);
    settings_t s = default_settings;
    channel_t c = cps_getDefaultChannel();
    REQUIRE(settingsFile_load(&s, &c) == -ENOENT);
    REQUIRE(same(s, default_settings));
    REQUIRE_FALSE(exists(SETTINGS_FILE_PATH));
    REQUIRE(readFile(SETTINGS_FILE_BAD_PATH) == damaged);

    // The next save writes a new file, the damaged one stays aside
    REQUIRE(settingsFile_save(&saved, &vfo) == 0);
    REQUIRE(settingsFile_load(&s, &c) == 0);
    REQUIRE(same(s, saved));
    REQUIRE(exists(SETTINGS_FILE_BAD_PATH));
}

TEST_CASE("Settings file: the temporary file after a cut before the rename",
          "[settings][fs]")
{
    freshVolume();

    const settings_t saved = someSettings(2310004);
    const channel_t vfo = someChannel(438000000);
    REQUIRE(settingsFile_save(&saved, &vfo) == 0);
    REQUIRE(fs_rename(SETTINGS_FILE_PATH, SETTINGS_FILE_TMP_PATH) == 0);

    settings_t s = default_settings;
    channel_t c = cps_getDefaultChannel();
    REQUIRE(settingsFile_load(&s, &c) == 0);
    REQUIRE(same(s, saved));
    REQUIRE(same(c, vfo));
}

TEST_CASE("Settings file: a file of shorter structures", "[settings][fs]")
{
    freshVolume();

    // As an older firmware, whose settings_t ended 8 bytes earlier
    const settings_t saved = someSettings(2310005);
    const channel_t vfo = someChannel(439000000);
    const uint16_t settingsSize = sizeof(saved) - 8;
    const uint16_t channelSize = sizeof(vfo);

    std::vector<uint8_t> payload(settingsSize + channelSize);
    memcpy(payload.data(), &saved, settingsSize);
    memcpy(payload.data() + settingsSize, &vfo, channelSize);
    const uint16_t crc = crc_ccitt(payload.data(), payload.size());
    const uint8_t header[HEADER_SIZE] = {
        'O',
        'S',
        'T',
        'F',
        1,
        0,
        (uint8_t)settingsSize,
        (uint8_t)(settingsSize >> 8),
        (uint8_t)channelSize,
        (uint8_t)(channelSize >> 8),
        (uint8_t)crc,
        (uint8_t)(crc >> 8),
    };
    std::vector<uint8_t> file(header, header + HEADER_SIZE);
    file.insert(file.end(), payload.begin(), payload.end());
    REQUIRE(fs_mkdir(SETTINGS_FILE_DIR) == 0);
    writeFile(SETTINGS_FILE_PATH, file);

    settings_t s = default_settings;
    memset(reinterpret_cast<uint8_t *>(&s) + settingsSize, 0x5A, 8);
    const settings_t filler = s;
    channel_t c = cps_getDefaultChannel();
    REQUIRE(settingsFile_load(&s, &c) == 0);
    REQUIRE(memcmp(&s, &saved, settingsSize) == 0);
    REQUIRE(memcmp(reinterpret_cast<uint8_t *>(&s) + settingsSize,
                   reinterpret_cast<const uint8_t *>(&filler) + settingsSize, 8)
            == 0);
    REQUIRE(same(c, vfo));
}

TEST_CASE("Settings file: a save survives power cuts", "[settings][fs]")
{
    freshVolume();

    const settings_t oldSettings = someSettings(2310006);
    const channel_t oldVfo = someChannel(144800000);
    const settings_t newSettings = someSettings(2310007);
    const channel_t newVfo = someChannel(432100000);
    REQUIRE(settingsFile_save(&oldSettings, &oldVfo) == 0);

    bool completed = false;
    for (long ops = 0; !completed; ops++) {
        posixFlash_cutAfter(ops);
        int ret = settingsFile_save(&newSettings, &newVfo);
        completed = !posixFlash_cutHappened();
        posixFlash_cutAfter(-1);
        REQUIRE(((ret == 0) || !completed));

        // Restart
        REQUIRE(fs_unmount() == 0);
        REQUIRE(fs_mount() == 0);

        settings_t s = default_settings;
        channel_t c = cps_getDefaultChannel();
        REQUIRE(settingsFile_load(&s, &c) == 0);
        const bool isOld = same(s, oldSettings) && same(c, oldVfo);
        const bool isNew = same(s, newSettings) && same(c, newVfo);
        REQUIRE((isOld || isNew));
        REQUIRE_FALSE(exists(SETTINGS_FILE_BAD_PATH));
        if (completed)
            REQUIRE(isNew);

        if (isNew)
            REQUIRE(settingsFile_save(&oldSettings, &oldVfo) == 0);
        REQUIRE(ops < 1000);
    }
}

TEST_CASE("Settings file: the state moves from the sector to the file",
          "[settings][fs]")
{
    freshVolume();

    // The sector holds what the firmware before the file saved
    const settings_t sector = someSettings(2310008);
    const channel_t sectorVfo = someChannel(145600000);
    REQUIRE(nvm_writeSettingsAndVfo(&sector, &sectorVfo) == 0);

    state_init();
    REQUIRE(state.settings.dmr_id == 2310008);
    REQUIRE(state.channel.rx_frequency == 145600000);
    REQUIRE_FALSE(exists(SETTINGS_FILE_PATH));
    REQUIRE_FALSE(exists(CONFIG_SETTINGS_PATH));

    // A change saved goes to the text file (CONFIG_SETTINGS_INI), the sector stays as it was
    state.settings.dmr_id = 2310009;
    state_terminate();
    REQUIRE(exists(CONFIG_SETTINGS_PATH));

    settings_t s;
    channel_t c;
    REQUIRE(nvm_readSettings(&s) == 0);
    REQUIRE(nvm_readVfoChannelData(&c) == 0);
    REQUIRE(s.dmr_id == 2310008);

    // Next boot: from the file
    state_init();
    REQUIRE(state.settings.dmr_id == 2310009);
    REQUIRE(state.channel.rx_frequency == 145600000);
    state_terminate();

    // No volume: the sector, as before
    REQUIRE(fs_unmount() == 0);
    state_init();
    REQUIRE(state.settings.dmr_id == 2310008);
    state.settings.dmr_id = 2310010;
    state_terminate();
    REQUIRE(nvm_readSettings(&s) == 0);
    REQUIRE(s.dmr_id == 2310010);
    REQUIRE(fs_mount() == 0);
}

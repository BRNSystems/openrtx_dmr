/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "core/fs.h"
#include "drivers/CPS/cps_io_fs.h"
#include "interfaces/nvmem.h"

/*
 * The codeplug files on the Linux flash file system, in a fresh directory:
 * two contacts (the second an unused slot), three channels (the middle one
 * unused) and two zones.
 */
static constexpr uint32_t ZONE_A[] = { 0, 2 };
static constexpr uint32_t ZONE_B[] = { 2 };

static void freshVolume()
{
    static bool opened = false;

    if (!opened) {
        char cwd[PATH_MAX];
        REQUIRE(getcwd(cwd, sizeof(cwd)) != nullptr);
        char dir[PATH_MAX];
        REQUIRE(snprintf(dir, sizeof(dir), "%s/cps_fs_test_XXXXXX", cwd)
                < static_cast<int>(sizeof(dir)));
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        opened = true;
    }

    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
    REQUIRE(fs_mkdir(CPS_FS_DIR) == 0);
}

static void append(std::vector<uint8_t> &out, const void *data, size_t len)
{
    const uint8_t *p = static_cast<const uint8_t *>(data);
    out.insert(out.end(), p, p + len);
}

static void appendZone(std::vector<uint8_t> &out, const char *name,
                       const uint32_t *channels, uint16_t count)
{
    bankHdr_t hdr = {};
    strcpy(hdr.name, name);
    hdr.ch_count = count;
    append(out, &hdr, sizeof(hdr));
    append(out, channels, count * sizeof(uint32_t));
}

static std::vector<uint8_t> codeplug()
{
    std::vector<uint8_t> out;

    cps_header_t header = {};
    header.magic = CPS_MAGIC;
    header.version_number = CPS_VERSION_NUMBER;
    header.ct_count = 2;
    header.ch_count = 3;
    header.b_count = 2;
    append(out, &header, sizeof(header));

    contact_t contacts[2] = {};
    strcpy(contacts[0].name, "TG 9");
    contacts[0].mode = OPMODE_DMR;
    contacts[0].info.dmr.id = 9;
    append(out, contacts, sizeof(contacts));

    channel_t channels[3] = {};
    strcpy(channels[0].name, "Local");
    channels[0].rx_frequency = 433450000;
    strcpy(channels[2].name, "Repeater");
    channels[2].rx_frequency = 438800000;
    append(out, channels, sizeof(channels));

    uint32_t offsets[2] = { 0, sizeof(bankHdr_t) + sizeof(ZONE_A) };
    append(out, offsets, sizeof(offsets));
    appendZone(out, "Zone A", ZONE_A, 2);
    appendZone(out, "Zone B", ZONE_B, 1);

    return out;
}

static void writeFile(const char *path, const std::vector<uint8_t> &data)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
}

TEST_CASE("Codeplug file: missing or bad", "[cps][fs]")
{
    freshVolume();
    channel_t channel;

    REQUIRE(cpsFs_check() == -ENOENT);
    REQUIRE(cpsFs_readChannel(&channel, 0) == -ENOENT);

    std::vector<uint8_t> data = codeplug();
    data[0] ^= 0xFF;
    writeFile(CPS_FS_CODEPLUG, data);
    REQUIRE(cpsFs_check() == -EINVAL);
    REQUIRE(cpsFs_readChannel(&channel, 0) == -EINVAL);
}

TEST_CASE("Codeplug file: records, unused slots, zones", "[cps][fs]")
{
    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());
    REQUIRE(cpsFs_check() == 0);

    contact_t contact;
    REQUIRE(cpsFs_readContact(&contact, 0) == 0);
    REQUIRE(strcmp(contact.name, "TG 9") == 0);
    REQUIRE(contact.info.dmr.id == 9);
    REQUIRE(cpsFs_readContact(&contact, 1) == -ENOENT);
    REQUIRE(cpsFs_readContact(&contact, 2) == -ENOENT);

    channel_t channel;
    REQUIRE(cpsFs_readChannel(&channel, 0) == 0);
    REQUIRE(strcmp(channel.name, "Local") == 0);
    REQUIRE(cpsFs_readChannel(&channel, 1) == -ENOENT);
    REQUIRE(cpsFs_readChannel(&channel, 2) == 0);
    REQUIRE(channel.rx_frequency == 438800000);
    REQUIRE(cpsFs_readChannel(&channel, 3) == -ENOENT);

    // By name: the unused slot 1 is passed over, and never found
    REQUIRE(cpsFs_findChannel("LOCAL") == 0);
    REQUIRE(cpsFs_findChannel(channel.name) == 2);
    REQUIRE(cpsFs_findChannel("Loca") == -ENOENT);
    REQUIRE(cpsFs_findChannel("") == -ENOENT);

    bankHdr_t bank;
    REQUIRE(cpsFs_readBankHeader(&bank, 1) == 0);
    REQUIRE(strcmp(bank.name, "Zone B") == 0);
    REQUIRE(bank.ch_count == 1);
    REQUIRE(cpsFs_readBankHeader(&bank, 2) == -ENOENT);
    REQUIRE(cpsFs_readBankData(0, 0) == 0);
    REQUIRE(cpsFs_readBankData(0, 1) == 2);
    REQUIRE(cpsFs_readBankData(0, 2) == -ENOENT);
    REQUIRE(cpsFs_readBankData(1, 0) == 2);
}

TEST_CASE("Codeplug file: records found in small parts", "[cps][fs]")
{
    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());
    struct cpsMatch match = {};
    uint16_t pos = 0;

    // Part of the name in any case; the search goes on after a match
    match.text = "EA";
    REQUIRE(cpsFs_find(CPS_TABLE_CHANNELS, &match, &pos, 1) == -EAGAIN);
    REQUIRE(pos == 1);
    REQUIRE(cpsFs_find(CPS_TABLE_CHANNELS, &match, &pos, 10) == 2);
    REQUIRE(pos == 3);
    REQUIRE(cpsFs_find(CPS_TABLE_CHANNELS, &match, &pos, 10) == -ENOENT);

    match.text = "zone";
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_BANKS, &match, &pos, 10) == 0);
    REQUIRE(cpsFs_find(CPS_TABLE_BANKS, &match, &pos, 10) == 1);
    REQUIRE(cpsFs_find(CPS_TABLE_BANKS, &match, &pos, 10) == -ENOENT);

    // No text: an unused slot
    match.text = "";
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_CHANNELS, &match, &pos, 10) == 1);
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_CONTACTS, &match, &pos, 10) == 1);
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_BANKS, &match, &pos, 10) == -ENOENT);

    // The same station, whatever its name
    contact_t station = {};
    station.mode = OPMODE_DMR;
    station.info.dmr.id = 9;
    match.station = &station;
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_CONTACTS, &match, &pos, 10) == 0);
    station.info.dmr.contactType = PRIVATE;
    pos = 0;
    REQUIRE(cpsFs_find(CPS_TABLE_CONTACTS, &match, &pos, 10) == -ENOENT);
}

TEST_CASE("Codeplug file: a channel written in place", "[cps][fs]")
{
    freshVolume();
    std::vector<uint8_t> data = codeplug();
    writeFile(CPS_FS_CODEPLUG, data);

    channel_t channel;
    REQUIRE(cpsFs_readChannel(&channel, 2) == 0);
    channel.rx_frequency = 145500000;
    REQUIRE(cpsFs_writeChannel(&channel, 2) == 0);
    REQUIRE(cpsFs_writeChannel(&channel, 4) == -ENOENT);

    REQUIRE(cpsFs_readChannel(&channel, 2) == 0);
    REQUIRE(channel.rx_frequency == 145500000);
    REQUIRE(strcmp(channel.name, "Repeater") == 0);

    struct fsInfo info;
    REQUIRE(fs_stat(CPS_FS_CODEPLUG, &info) == 0);
    REQUIRE(info.size == data.size());
    REQUIRE(cpsFs_readBankData(1, 0) == 2);
}

TEST_CASE("Codeplug file: RX group lists", "[cps][fs]")
{
    freshVolume();
    uint32_t ids[CPS_FS_RXGROUP_MAX];

    REQUIRE(cpsFs_readRxGroup(1, ids, CPS_FS_RXGROUP_MAX) == -ENOENT);

    std::vector<uint8_t> data(2 * CPS_FS_RXGROUP_MAX * sizeof(uint32_t));
    uint32_t list2[] = { 91, 2308, 0 };
    memcpy(data.data() + CPS_FS_RXGROUP_MAX * sizeof(uint32_t), list2,
           sizeof(list2));
    writeFile(CPS_FS_RXGROUPS, data);

    REQUIRE(cpsFs_readRxGroup(0, ids, CPS_FS_RXGROUP_MAX) == -ENOENT);
    REQUIRE(cpsFs_readRxGroup(1, ids, CPS_FS_RXGROUP_MAX) == 0);
    REQUIRE(cpsFs_readRxGroup(2, ids, CPS_FS_RXGROUP_MAX) == 2);
    REQUIRE(ids[0] == 91);
    REQUIRE(ids[1] == 2308);
    REQUIRE(cpsFs_readRxGroup(2, ids, 1) == 1);
    REQUIRE(cpsFs_readRxGroup(3, ids, CPS_FS_RXGROUP_MAX) == -ENOENT);
}

TEST_CASE("Codeplug file: RX group lists written", "[cps][fs]")
{
    freshVolume();
    uint32_t ids[CPS_FS_RXGROUP_MAX + 1];
    const uint32_t three[] = { 91, 2300, 16777215 };
    const uint32_t one[] = { 9 };

    // The file is made, with the lists before the written one empty
    REQUIRE(cpsFs_writeRxGroup(3, three, 3) == 0);
    REQUIRE(cpsFs_readRxGroup(1, ids, CPS_FS_RXGROUP_MAX) == 0);
    REQUIRE(cpsFs_readRxGroup(2, ids, CPS_FS_RXGROUP_MAX) == 0);
    REQUIRE(cpsFs_readRxGroup(3, ids, CPS_FS_RXGROUP_MAX) == 3);
    REQUIRE(memcmp(ids, three, sizeof(three)) == 0);

    // A shorter list leaves nothing behind, the others stay
    REQUIRE(cpsFs_writeRxGroup(1, three, 3) == 0);
    REQUIRE(cpsFs_writeRxGroup(1, one, 1) == 0);
    REQUIRE(cpsFs_readRxGroup(1, ids, CPS_FS_RXGROUP_MAX) == 1);
    REQUIRE(ids[0] == 9);
    REQUIRE(cpsFs_readRxGroup(3, ids, CPS_FS_RXGROUP_MAX) == 3);
    REQUIRE(cpsFs_writeRxGroup(3, ids, 0) == 0);
    REQUIRE(cpsFs_readRxGroup(3, ids, CPS_FS_RXGROUP_MAX) == 0);

    for (auto &id : ids)
        id = 1;
    REQUIRE(cpsFs_writeRxGroup(2, ids, CPS_FS_RXGROUP_MAX) == 0);
    REQUIRE(cpsFs_readRxGroup(2, ids, CPS_FS_RXGROUP_MAX)
            == CPS_FS_RXGROUP_MAX);
    REQUIRE(cpsFs_writeRxGroup(2, ids, CPS_FS_RXGROUP_MAX + 1) == -ENOSPC);
    REQUIRE(cpsFs_writeRxGroup(0, ids, 1) == -EINVAL);
}

TEST_CASE("Codeplug file: slots, contacts and zones written in place",
          "[cps][fs]")
{
    freshVolume();
    std::vector<uint8_t> data = codeplug();
    writeFile(CPS_FS_CODEPLUG, data);

    struct cpsSlots slots;
    REQUIRE(cpsFs_slots(&slots) == 0);
    REQUIRE(slots.contacts == 2);
    REQUIRE(slots.channels == 3);
    REQUIRE(slots.banks == 2);

    // A contact into the unused slot, then the first one emptied
    contact_t contact = {};
    strcpy(contact.name, "TG 91");
    contact.mode = OPMODE_DMR;
    contact.info.dmr.id = 91;
    REQUIRE(cpsFs_writeContact(&contact, 1) == 0);
    REQUIRE(cpsFs_writeContact(&contact, 3) == -ENOENT);
    contact_t empty = {};
    REQUIRE(cpsFs_writeContact(&empty, 0) == 0);
    REQUIRE(cpsFs_readContact(&contact, 0) == -ENOENT);
    REQUIRE(cpsFs_readContact(&contact, 1) == 0);
    REQUIRE(contact.info.dmr.id == 91);

    // Zone A shrinks to one channel and is renamed, grows back into its
    // two, then past them, which moves zone B
    bankHdr_t bank = {};
    strcpy(bank.name, "Zone C");
    bank.ch_count = 1;
    const uint32_t one[] = { 2 };
    REQUIRE(cpsFs_writeBank(&bank, one, 0) == 0);
    REQUIRE(cpsFs_readBankHeader(&bank, 0) == 0);
    REQUIRE(strcmp(bank.name, "Zone C") == 0);
    REQUIRE(bank.ch_count == 1);
    REQUIRE(cpsFs_readBankData(0, 0) == 2);
    REQUIRE(cpsFs_readBankData(0, 1) == -ENOENT);
    REQUIRE(cpsFs_readBankData(1, 0) == 2);

    const uint32_t three[] = { 0, 1, 2 };
    bank.ch_count = 2;
    REQUIRE(cpsFs_writeBank(&bank, three, 0) == 0);
    struct fsInfo info;
    REQUIRE(fs_stat(CPS_FS_CODEPLUG, &info) == 0);
    REQUIRE(info.size == data.size());

    bank.ch_count = 3;
    REQUIRE(cpsFs_writeBank(&bank, three, 0) == 0);
    REQUIRE(cpsFs_readBankData(0, 2) == 2);
    REQUIRE(cpsFs_readBankData(1, 0) == 2);
    REQUIRE(cpsFs_writeBank(&bank, three, 3) == -ENOENT);
    REQUIRE(fs_stat(CPS_FS_CODEPLUG, &info) == 0);
    REQUIRE(info.size == data.size() + sizeof(uint32_t));
}

TEST_CASE("Codeplug file: append preserves existing records", "[cps][fs]")
{
    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());

    contact_t contact = {};
    strcpy(contact.name, "New contact");
    contact.mode = OPMODE_DMR;
    contact.info.dmr.id = 91;
    REQUIRE(cpsFs_writeContact(&contact, 2) == 0);

    channel_t channel = {};
    strcpy(channel.name, "New channel");
    REQUIRE(cpsFs_writeChannel(&channel, 3) == 0);

    bankHdr_t bank = {};
    strcpy(bank.name, "New zone");
    bank.ch_count = 1;
    const uint32_t list[] = { 3 };
    REQUIRE(cpsFs_writeBank(&bank, list, 2) == 0);

    REQUIRE(cpsFs_readContact(&contact, 0) == 0);
    REQUIRE(strcmp(contact.name, "TG 9") == 0);
    REQUIRE(cpsFs_readChannel(&channel, 2) == 0);
    REQUIRE(strcmp(channel.name, "Repeater") == 0);
    REQUIRE(cpsFs_readBankData(0, 1) == 2);
    REQUIRE(cpsFs_readBankData(1, 0) == 2);
    REQUIRE(cpsFs_readBankHeader(&bank, 2) == 0);
    REQUIRE(strcmp(bank.name, "New zone") == 0);
    REQUIRE(cpsFs_readBankData(2, 0) == 3);
}

static channel_t namedChannel(const char *name)
{
    channel_t channel = {};
    strcpy(channel.name, name);
    return channel;
}

static std::string channelName(const uint16_t pos)
{
    channel_t channel;
    return (cpsFs_readChannel(&channel, pos) == 0) ? channel.name : "";
}

static std::vector<uint8_t> readFile(const char *path)
{
    struct fsFile *f;
    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    std::vector<uint8_t> data(fs_size(f));
    REQUIRE(fs_read(f, data.data(), data.size()) == (int)data.size());
    REQUIRE(fs_close(f) == 0);
    return data;
}

TEST_CASE("Codeplug file: a batch equals single writes", "[cps][fs][batch]")
{
    const int kind = GENERATE(0, 1, 2);
    const contact_t contact = [] {
        contact_t ct = {};
        strcpy(ct.name, "TG 91");
        ct.mode = OPMODE_DMR;
        ct.info.dmr.id = 91;
        return ct;
    }();
    bankHdr_t bank = {};
    strcpy(bank.name, "Changed");
    bank.ch_count = 3;
    const uint32_t list[] = { 2, 1, 0 };

    const auto writeAll = [&]() {
        if (kind == CPS_TABLE_CONTACTS) {
            REQUIRE(cpsFs_writeContact(&contact, 1) == 0);
            REQUIRE(cpsFs_writeContact(&contact, 2) == 0);
            REQUIRE(cpsFs_writeContact(&contact, 4) == -ENOENT);
        } else if (kind == CPS_TABLE_CHANNELS) {
            const channel_t channel = namedChannel("New");
            REQUIRE(cpsFs_writeChannel(&channel, 1) == 0);
            REQUIRE(cpsFs_writeChannel(&channel, 3) == 0);
            REQUIRE(cpsFs_writeChannel(&channel, 4) == 0);
            REQUIRE(cpsFs_writeChannel(&channel, 6) == -ENOENT);
        } else {
            REQUIRE(cpsFs_writeBank(&bank, list, 0) == 0);
            REQUIRE(cpsFs_writeBank(&bank, list, 2) == 0);
            REQUIRE(cpsFs_writeBank(&bank, list, 4) == -ENOENT);
        }
    };

    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());
    writeAll();
    const std::vector<uint8_t> single = readFile(CPS_FS_CODEPLUG);

    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());
    REQUIRE(cpsFs_beginBatch(static_cast<enum cpsTable>(kind)) == 0);
    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == -EBUSY);
    writeAll();
    REQUIRE(cpsFs_endBatch() == 0);
    REQUIRE(cpsFs_endBatch() == -EINVAL);
    REQUIRE(readFile(CPS_FS_CODEPLUG) == single);

    // Nothing left behind, nothing left open
    struct fsInfo info;
    REQUIRE(fs_stat(CPS_FS_DIR "/table.tmp", &info) == -ENOENT);
    REQUIRE(fs_stat(CPS_FS_DIR "/codeplug.tmp", &info) == -ENOENT);
    REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_mount() == 0);
}

TEST_CASE("Codeplug file: a batch out of order", "[cps][fs][batch]")
{
    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());

    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == 0);
    channel_t channel = namedChannel("Late");
    REQUIRE(cpsFs_writeChannel(&channel, 3) == 0);
    channel = namedChannel("Early");
    REQUIRE(cpsFs_writeChannel(&channel, 0) == 0);
    // The owner reads what it wrote
    REQUIRE(channelName(0) == "Early");
    REQUIRE(channelName(3) == "Late");
    channel = namedChannel("Again");
    REQUIRE(cpsFs_writeChannel(&channel, 0) == 0);
    REQUIRE(cpsFs_endBatch() == 0);

    REQUIRE(channelName(0) == "Again");
    REQUIRE(channelName(1) == "");
    REQUIRE(channelName(2) == "Repeater");
    REQUIRE(channelName(3) == "Late");
    REQUIRE(cpsFs_readBankData(1, 0) == 2);
}

TEST_CASE("Codeplug file: a batch and other threads", "[cps][fs][batch]")
{
    freshVolume();
    const std::vector<uint8_t> before = codeplug();
    writeFile(CPS_FS_CODEPLUG, before);

    // Without a write the file stays as it is
    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == 0);
    REQUIRE(cpsFs_endBatch() == 0);
    REQUIRE(readFile(CPS_FS_CODEPLUG) == before);

    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == 0);
    const channel_t channel = namedChannel("Batch");
    REQUIRE(cpsFs_writeChannel(&channel, 0) == 0);

    std::string seen;
    int written = 0;
    int ended = 0;
    std::thread other([&] {
        seen = channelName(0);
        written = cpsFs_writeChannel(&channel, 1);
        ended = cpsFs_endBatch();
    });
    other.join();
    REQUIRE(seen == "Local");
    REQUIRE(written == -EBUSY);
    REQUIRE(ended == -EINVAL);

    REQUIRE(cpsFs_endBatch() == 0);
    REQUIRE(channelName(0) == "Batch");
    REQUIRE(cpsFs_writeChannel(&channel, 1) == 0);
}

/// Files until there is no room, large ones first.
static void fillVolume()
{
    int number = 0;

    for (const size_t size : { 65536, 4096 }) {
        const std::vector<uint8_t> data(size, 0xA5);
        int ret = 0;

        while (ret == 0) {
            const std::string path = "/fill" + std::to_string(number++);
            struct fsFile *f;

            ret = fs_open(&f, path.c_str(), FS_O_WRITE | FS_O_CREATE);
            if (ret < 0)
                break;
            const int written = fs_write(f, data.data(), size);
            ret = fs_close(f);
            if (written != (int)size)
                ret = -ENOSPC;
        }
    }
}

TEST_CASE("A batch that finds no room leaves no file open", "[cps][fs]")
{
    channel_t channel = {};

    freshVolume();
    writeFile(CPS_FS_CODEPLUG, codeplug());
    strcpy(channel.name, "New");
    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == 0);
    for (uint16_t i = 0; i < 300; i++)
        REQUIRE(cpsFs_writeChannel(&channel, i) == 0);
    REQUIRE(cpsFs_endBatch() == 0);

    REQUIRE(cpsFs_beginBatch(CPS_TABLE_CHANNELS) == 0);
    REQUIRE(cpsFs_writeChannel(&channel, 1) == 0);
    fillVolume();

    // The step back copies the rest of the table: there is no room for it
    REQUIRE(cpsFs_writeChannel(&channel, 0) < 0);
    REQUIRE(cpsFs_endBatch() < 0);
    REQUIRE(cpsFs_check() == 0);
    REQUIRE(fs_unmount() == 0);
}

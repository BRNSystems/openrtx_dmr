/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "core/cps.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"
}
#include "core/fs.h"
#include "core/zone_share.h"

/*
 * The codeplug of codeplug_csv.cpp: three channels (the second unused) and
 * zones A and B; the receiver has six channel slots, the first one holding
 * the channel Zone A shares, and three zone slots.
 */
static constexpr uint32_t ZONE_A[] = { 0, 2 };
static constexpr uint32_t ZONE_B[] = { 2 };
static std::string cpsPath;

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

static void freshCodeplug(bool receiver = false)
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/zone_share_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        cpsPath = std::string(dir) + "/test.rtxc";
        opened = true;
    } else {
        cps_close();
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);

    std::vector<uint8_t> out;
    cps_header_t header = {};
    header.magic = CPS_MAGIC;
    header.version_number = CPS_VERSION_NUMBER;
    header.ct_count = 2;
    header.ch_count = receiver ? 6 : 3;
    header.b_count = receiver ? 3 : 2;
    append(out, &header, sizeof(header));

    contact_t contacts[2] = {};
    strcpy(contacts[0].name, "TG 9");
    contacts[0].mode = OPMODE_DMR;
    contacts[0].info.dmr.id = 9;
    append(out, contacts, sizeof(contacts));

    channel_t channels[6] = {};
    const size_t chCount = receiver ? 6 : 3;
    strcpy(channels[0].name, "Local");
    channels[0].mode = OPMODE_FM;
    channels[0].rx_frequency = 433450000;
    channels[0].tx_frequency = 433450000;
    channels[0].power = 1000;
    if (!receiver) {
        strcpy(channels[2].name, "Repeater, DMR");
        channels[2].mode = OPMODE_DMR;
        channels[2].rx_frequency = 438800000;
        channels[2].tx_frequency = 431200000;
        channels[2].dmr.dmr_timeslot = 2;
    }
    append(out, channels, chCount * sizeof(channel_t));

    if (receiver) {
        uint32_t offsets[3] = { 0, sizeof(bankHdr_t) + sizeof(ZONE_B),
                                2 * (sizeof(bankHdr_t) + sizeof(ZONE_B)) };
        append(out, offsets, sizeof(offsets));
        appendZone(out, "Mine", ZONE_B, 1);
        appendZone(out, "", ZONE_B, 0);
        appendZone(out, "", ZONE_B, 0);
    } else {
        uint32_t offsets[2] = { 0, sizeof(bankHdr_t) + sizeof(ZONE_A) };
        append(out, offsets, sizeof(offsets));
        appendZone(out, "Zone A", ZONE_A, 2);
        appendZone(out, "Zone B", ZONE_B, 1);
    }

    FILE *f = fopen(cpsPath.c_str(), "wb");
    REQUIRE(f != nullptr);
    REQUIRE(fwrite(out.data(), 1, out.size(), f) == out.size());
    fclose(f);
    REQUIRE(cps_open(const_cast<char *>(cpsPath.c_str())) == 0);
}

static std::string readText(const char *path)
{
    struct fsFile *f;
    std::string text;
    char buf[128];
    int n;

    REQUIRE(fs_open(&f, path, FS_O_READ) == 0);
    while ((n = fs_read(f, buf, sizeof(buf))) > 0)
        text.append(buf, (size_t)n);
    REQUIRE(fs_close(f) == 0);

    return text;
}

static void writeText(const char *path, const std::string &text)
{
    struct fsFile *f;

    REQUIRE(fs_open(&f, path, FS_O_WRITE | FS_O_CREATE | FS_O_TRUNC) == 0);
    REQUIRE(fs_write(f, text.data(), text.size()) == (int)text.size());
    REQUIRE(fs_close(f) == 0);
}


static void putInbox(const char *path, const std::string &text)
{
    fs_mkdir("/inbox");
    writeText(path, text);
}

static std::string zoneFile()
{
    char path[FS_PATH_MAX + 1];

    REQUIRE(zoneShare_export(0, path, sizeof(path)) == 0);
    REQUIRE(std::string(path) == "/share/Zone_A.zone.csv");
    return readText(path);
}

TEST_CASE("Zone share export", "[zone][cps]")
{
    freshCodeplug();

    const std::string text = zoneFile();
    INFO(text);
    REQUIRE(text.rfind("#zone,Zone A\nnumber,name,mode,rx_hz,tx_hz,", 0) == 0);
    REQUIRE(text.find("\n1,Local,fm,433450000,433450000,") != std::string::npos);
    REQUIRE(text.find("\n2,\"Repeater, DMR\",dmr,438800000,431200000,")
            != std::string::npos);
    // Indices of this codeplug are not carried: contact, scan_list, group_list
    REQUIRE(zoneShare_isZoneFile("Zone_A.zone.csv"));
    REQUIRE_FALSE(zoneShare_isZoneFile("zone.csv"));
    REQUIRE_FALSE(zoneShare_isZoneFile(".zone.csv"));

    char path[FS_PATH_MAX + 1];
    REQUIRE(zoneShare_export(5, path, sizeof(path)) == -ENOENT);
}

TEST_CASE("Zone share import into another codeplug", "[zone][cps]")
{
    freshCodeplug();
    const std::string text = zoneFile();
    putInbox("/inbox/Zone_A.zone.csv", text);

    freshCodeplug(true);
    // The volume was formatted again: the file comes with the receiver
    putInbox("/inbox/Zone_A.zone.csv", text);

    zoneShareReport report = {};
    REQUIRE(zoneShare_import("/inbox/Zone_A.zone.csv", &report) == 0);
    // "Local" is in the receiver already, the repeater is new
    REQUIRE(report.reused == 1);
    REQUIRE(report.added == 1);
    REQUIRE(report.skipped == 0);
    REQUIRE(report.zone == 2);

    bankHdr_t hdr;
    REQUIRE(cps_readBankHeader(&hdr, 1) == 0);
    REQUIRE(std::string(hdr.name) == "Zone A");
    REQUIRE(hdr.ch_count == 2);
    REQUIRE(cps_readBankData(1, 0) == 0);
    int repeater = cps_readBankData(1, 1);
    REQUIRE(repeater >= 1);
    channel_t ch;
    REQUIRE(cps_readChannel(&ch, (uint16_t)repeater) == 0);
    REQUIRE(std::string(ch.name) == "Repeater, DMR");
    REQUIRE(ch.rx_frequency == 438800000);
    REQUIRE(ch.tx_frequency == 431200000);
    REQUIRE(ch.mode == OPMODE_DMR);
    // The zone the receiver had stays
    REQUIRE(cps_readBankHeader(&hdr, 0) == 0);
    REQUIRE(std::string(hdr.name) == "Mine");

    SECTION("Again: everything is reused, the zone replaced")
    {
        REQUIRE(zoneShare_import("/inbox/Zone_A.zone.csv", &report) == 0);
        REQUIRE(report.added == 0);
        REQUIRE(report.reused == 2);
        REQUIRE(report.zone == 2);
    }
}

TEST_CASE("Zone share import refuses what is not a zone file", "[zone][cps]")
{
    freshCodeplug(true);
    zoneShareReport report = {};

    writeText("/a.csv", "number,name,rx_hz\n1,X,145500000\n");
    REQUIRE(zoneShare_import("/a.csv", &report) == -EINVAL);

    writeText("/b.csv", "#zone,Z\n1,X,145500000\n");
    REQUIRE(zoneShare_import("/b.csv", &report) == -EINVAL);

    REQUIRE(zoneShare_import("/missing.csv", &report) == -ENOENT);

    // Bad lines are skipped, good ones kept
    writeText("/c.csv", "#zone,Zed\nnumber,name,mode,rx_hz,tx_hz\n"
                       "1,Good,fm,145500000,145500000\n"
                       "2,,fm,1,1\n"
                       "3,Bad,fm,xx,1\n");
    REQUIRE(zoneShare_import("/c.csv", &report) == 0);
    REQUIRE(report.added == 1);
    REQUIRE(report.skipped == 2);

    SECTION("No free zone slot")
    {
        writeText("/d.csv", "#zone,Y\nnumber,name,mode,rx_hz,tx_hz\n"
                           "1,G2,fm,145600000,145600000\n");
        REQUIRE(zoneShare_import("/d.csv", &report) == 0);
        writeText("/e.csv", "#zone,W\nnumber,name,mode,rx_hz,tx_hz\n"
                           "1,G3,fm,145700000,145700000\n");
        REQUIRE(zoneShare_import("/e.csv", &report) == -ENOSPC);
    }
}

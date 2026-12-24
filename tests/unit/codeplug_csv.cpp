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
#include "core/codeplug_csv.h"
#include "core/csv.h"
#include "core/fs.h"

/*
 * A codeplug in a host file (cps_io_libc.c) of two contacts, three
 * channels (the second unused) and two zones; the CSV files on a fresh
 * volume of the emulated flash.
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

static void freshCodeplug()
{
    static bool opened = false;

    if (!opened) {
        char dir[] = "/tmp/codeplug_csv_test_XXXXXX";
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
    channels[0].mode = OPMODE_FM;
    channels[0].rx_frequency = 433450000;
    channels[0].tx_frequency = 433450000;
    channels[0].power = 1000;
    strcpy(channels[2].name, "Repeater, DMR");
    channels[2].mode = OPMODE_DMR;
    channels[2].rx_frequency = 438800000;
    channels[2].tx_frequency = 431200000;
    channels[2].dmr.dmr_timeslot = 2;
    append(out, channels, sizeof(channels));

    uint32_t offsets[2] = { 0, sizeof(bankHdr_t) + sizeof(ZONE_A) };
    append(out, offsets, sizeof(offsets));
    appendZone(out, "Zone A", ZONE_A, 2);
    appendZone(out, "Zone B", ZONE_B, 1);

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

TEST_CASE("CSV fields", "[csv]")
{
    char line[64] = "a,\"b, c\",\"say \"\"hi\"\"\",,last";
    char *fields[8];

    REQUIRE(csv_split(line, fields, 8) == 5);
    REQUIRE(std::string(fields[0]) == "a");
    REQUIRE(std::string(fields[1]) == "b, c");
    REQUIRE(std::string(fields[2]) == "say \"hi\"");
    REQUIRE(std::string(fields[3]) == "");
    REQUIRE(std::string(fields[4]) == "last");

    char open[] = "a,\"b";
    REQUIRE(csv_split(open, fields, 8) == -EINVAL);

    char out[24] = "";
    REQUIRE(csv_append(out, sizeof(out), "x") == 0);
    REQUIRE(csv_append(out, sizeof(out), "a,b") == 0);
    REQUIRE(csv_append(out, sizeof(out), "q\"") == 0);
    REQUIRE(std::string(out) == "x,\"a,b\",\"q\"\"\"");
    REQUIRE(csv_append(out, sizeof(out), "too long to fit") == -ENOSPC);
}

TEST_CASE("Codeplug export", "[csv][cps]")
{
    freshCodeplug();
    REQUIRE(codeplugCsv_export() == 0);

    const std::string channels = readText(CODEPLUG_CSV_CHANNELS);
    INFO(channels);
    REQUIRE(channels.rfind("number,name,mode,rx_hz,tx_hz,", 0) == 0);
    REQUIRE(channels.find("\n1,Local,fm,433450000,433450000,") != std::string::npos);
    REQUIRE(channels.find("\n2,") == std::string::npos);
    REQUIRE(channels.find("\n3,\"Repeater, DMR\",dmr,438800000,431200000,")
            != std::string::npos);

    const std::string contacts = readText(CODEPLUG_CSV_CONTACTS);
    REQUIRE(contacts == "number,name,mode,dmr_id,call_type,rx_tone,"
                        "m17_address\n1,TG 9,dmr,9,group,0,\n");

    const std::string zones = readText(CODEPLUG_CSV_ZONES);
    REQUIRE(zones == "number,name,channels\n1,Zone A,1 3\n2,Zone B,3\n");
    REQUIRE(readText(CODEPLUG_CSV_README).find("channels.csv")
            != std::string::npos);

    // Exported again unchanged: the files are not rewritten
    struct fsInfo before;
    REQUIRE(fs_stat(CODEPLUG_CSV_CHANNELS, &before) == 0);
    REQUIRE(codeplugCsv_export() == 0);
    REQUIRE(readText(CODEPLUG_CSV_CHANNELS) == channels);
}

TEST_CASE("Codeplug import", "[csv][cps]")
{
    freshCodeplug();
    REQUIRE(codeplugCsv_export() == 0);

    SECTION("Changes, a new channel, bad rows")
    {
        writeText(CODEPLUG_CSV_CHANNELS,
                  "number,name,rx_hz,tx_tone,mode,unknown\r\n"
                  "1,Home,145500000,88.5,,x\r\n"
                  "2,New,430100000,,fm,\n"
                  "3,,,,,\n"
                  "4,Past the slots,430000000,,fm,\n"
                  "1,,12x,,,\n");
        struct textReport report;
        REQUIRE(codeplugCsv_import(CODEPLUG_CSV_FILE_CHANNELS, true, &report)
                == 0);
        REQUIRE(report.applied == 3);
        REQUIRE(report.skipped == 2);
        REQUIRE(report.firstBad == 5);

        channel_t ch;
        REQUIRE(cps_readChannel(&ch, 0) == 0);
        REQUIRE(std::string(ch.name) == "Home");
        REQUIRE(ch.rx_frequency == 145500000);
        REQUIRE(ch.tx_frequency == 433450000);
        REQUIRE(ch.fm.txToneEn == 1);
        REQUIRE(cps_readChannel(&ch, 1) == 0);
        REQUIRE(std::string(ch.name) == "New");
        REQUIRE(ch.rx_frequency == 430100000);
        REQUIRE(cps_readChannel(&ch, 2) == 0);
        REQUIRE(std::string(ch.name) == "Repeater, DMR");
        REQUIRE(ch.dmr.dmr_timeslot == 2);
    }

    SECTION("Mirror and merge")
    {
        writeText(CODEPLUG_CSV_CHANNELS, "number,name\n3,Repeater\n");
        REQUIRE(codeplugCsv_import(CODEPLUG_CSV_FILE_CHANNELS, false,
                                   nullptr) == 0);
        channel_t ch;
        REQUIRE(cps_readChannel(&ch, 0) == 0);
        REQUIRE(std::string(ch.name) == "Local");

        REQUIRE(codeplugCsv_import(CODEPLUG_CSV_FILE_CHANNELS, true,
                                   nullptr) == 0);
        REQUIRE(cps_readChannel(&ch, 0) == 0);
        REQUIRE(ch.name[0] == '\0');
        REQUIRE(cps_readChannel(&ch, 2) == 0);
        REQUIRE(std::string(ch.name) == "Repeater");

        // A file without a header deletes nothing
        writeText(CODEPLUG_CSV_CHANNELS, "3,Repeater\n");
        REQUIRE(codeplugCsv_import(CODEPLUG_CSV_FILE_CHANNELS, true,
                                   nullptr) == -EINVAL);
        REQUIRE(cps_readChannel(&ch, 2) == 0);
        REQUIRE(std::string(ch.name) == "Repeater");
    }

    SECTION("Contacts and zones")
    {
        writeText(CODEPLUG_CSV_CONTACTS,
                  "number,name,mode,dmr_id,call_type,rx_tone,m17_address\n"
                  "1,TG 91,dmr,91,group,1,\n"
                  "2,Bob,dmr,2310001,private,0,\n");
        writeText(CODEPLUG_CSV_ZONES, "number,name,channels\n"
                                      "1,Zone A,3 1\n"
                                      "2,Zone C,\n");
        struct textReport report;
        REQUIRE(codeplugCsv_import(CODEPLUG_CSV_FILE_ALL, true, &report)
                == 0);
        REQUIRE(report.skipped == 0);

        contact_t ct;
        REQUIRE(cps_readContact(&ct, 0) == 0);
        REQUIRE(ct.info.dmr.id == 91);
        REQUIRE(ct.info.dmr.rx_tone == 1);
        REQUIRE(cps_readContact(&ct, 1) == 0);
        REQUIRE(std::string(ct.name) == "Bob");
        REQUIRE(ct.info.dmr.contactType == PRIVATE);

        bankHdr_t bank;
        REQUIRE(cps_readBankHeader(&bank, 0) == 0);
        REQUIRE(bank.ch_count == 2);
        REQUIRE(cps_readBankData(0, 0) == 2);
        REQUIRE(cps_readBankData(0, 1) == 0);
        REQUIRE(cps_readBankHeader(&bank, 1) == 0);
        REQUIRE(std::string(bank.name) == "Zone C");
        REQUIRE(bank.ch_count == 1);
    }
}

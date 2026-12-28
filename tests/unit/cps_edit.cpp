/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include "core/cps.h"
#include "drivers/CPS/cps_io_fs.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "rtx/rtx.h"
}
#include "core/cps_edit.h"
#include "core/fs.h"
#include "core/scan_list.h"

static constexpr struct cpsBand BANDS[] = {
    { 136000000, 174000000 },
    { 400000000, 480000000 },
};
static constexpr size_t BAND_COUNT = sizeof(BANDS) / sizeof(BANDS[0]);
static const char *const CHOICES[] = { "A", "B", "C" };

static void setup()
{
    static bool ready = false;

    if (!ready) {
        char dir[] = "/tmp/cps_edit_test_XXXXXX";
        REQUIRE(mkdtemp(dir) != nullptr);
        setenv("XDG_STATE_HOME", dir, 1);
        nvm_init();
        std::string path = std::string(dir) + "/test.rtxc";
        REQUIRE(cps_create(const_cast<char *>(path.c_str())) == 0);
        REQUIRE(cps_open(const_cast<char *>(path.c_str())) == 0);
        ready = true;
    }
    if (fs_isMounted())
        REQUIRE(fs_unmount() == 0);
    REQUIRE(fs_format() == 0);
}

static channel_t makeChannel(const char *name, freq_t freq)
{
    channel_t ch = {};
    strcpy(ch.name, name);
    ch.mode = OPMODE_FM;
    ch.rx_frequency = freq;
    ch.tx_frequency = freq;
    return ch;
}

static bankHdr_t makeZone(const char *name, uint16_t count)
{
    bankHdr_t hdr = {};
    strcpy(hdr.name, name);
    hdr.ch_count = count;
    return hdr;
}

TEST_CASE("Codeplug edit checks names", "[cps][edit]")
{
    REQUIRE(cpsEdit_checkName("Local") == 0);
    REQUIRE(cpsEdit_checkName("") == -EINVAL);
    REQUIRE(cpsEdit_checkName("   ") == -EINVAL);
    REQUIRE(cpsEdit_checkName("Tab\there") == -EINVAL);
    REQUIRE(cpsEdit_checkName("1234567890123456") == 0);
    REQUIRE(cpsEdit_checkName("12345678901234567") == -ERANGE);
}

TEST_CASE("Codeplug edit parses numbers in range", "[cps][edit]")
{
    const struct cpsField cc = { "CC", nullptr, 0, 15, CPS_FIELD_NUMBER };
    uint32_t value = 99;

    REQUIRE(cpsEdit_parse(&cc, "7", BANDS, BAND_COUNT, &value) == 0);
    REQUIRE(value == 7);
    REQUIRE(cpsEdit_parse(&cc, "16", BANDS, BAND_COUNT, &value) == -ERANGE);
    REQUIRE(cpsEdit_parse(&cc, "", BANDS, BAND_COUNT, &value) == -EINVAL);
    REQUIRE(cpsEdit_parse(&cc, "1a", BANDS, BAND_COUNT, &value) == -EINVAL);
    REQUIRE(cpsEdit_parse(&cc, "99999999999", BANDS, BAND_COUNT, &value)
            == -EINVAL);
    REQUIRE(value == 7);

    const struct cpsField id = { "ID", nullptr, 1, 0xFFFFFF, CPS_FIELD_NUMBER };
    REQUIRE(cpsEdit_parse(&id, "0", BANDS, BAND_COUNT, &value) == -ERANGE);
    REQUIRE(cpsEdit_parse(&id, "2220001", BANDS, BAND_COUNT, &value) == 0);
    REQUIRE(value == 2220001);
}

TEST_CASE("Codeplug edit parses frequencies in the bands", "[cps][edit]")
{
    const struct cpsField freq = { "RX", nullptr, 0, 0, CPS_FIELD_FREQ };
    uint32_t value = 0;

    REQUIRE(cpsEdit_parse(&freq, "145.5", BANDS, BAND_COUNT, &value) == 0);
    REQUIRE(value == 145500000);
    REQUIRE(cpsEdit_parse(&freq, "433.4125", BANDS, BAND_COUNT, &value) == 0);
    REQUIRE(value == 433412500);
    REQUIRE(cpsEdit_parse(&freq, "438", BANDS, BAND_COUNT, &value) == 0);
    REQUIRE(value == 438000000);
    REQUIRE(cpsEdit_parse(&freq, "300", BANDS, BAND_COUNT, &value) == -ERANGE);
    REQUIRE(cpsEdit_parse(&freq, "5000", BANDS, BAND_COUNT, &value) == -ERANGE);
    REQUIRE(cpsEdit_parse(&freq, "145.1234567", BANDS, BAND_COUNT, &value)
            == -EINVAL);
    REQUIRE(cpsEdit_parse(&freq, "1.4.5", BANDS, BAND_COUNT, &value)
            == -EINVAL);
    REQUIRE(cpsEdit_parse(&freq, ".", BANDS, BAND_COUNT, &value) == -EINVAL);
    REQUIRE(value == 438000000);
}

TEST_CASE("Codeplug edit steps and formats values", "[cps][edit]")
{
    const struct cpsField num = { "N", nullptr, 1, 2, CPS_FIELD_NUMBER };
    const struct cpsField choice = { "C", CHOICES, 0, 2, CPS_FIELD_ENUM };
    const struct cpsField freq = { "F", nullptr, 0, 0, CPS_FIELD_FREQ };
    const struct cpsField tone = { "T", nullptr, 0, 0, CPS_FIELD_TONE };
    char buf[16];

    REQUIRE(cpsEdit_step(&num, 2, true) == 1);
    REQUIRE(cpsEdit_step(&num, 1, false) == 2);
    REQUIRE(cpsEdit_step(&num, 0, true) == 1);
    REQUIRE(cpsEdit_step(&choice, 2, true) == 0);
    REQUIRE(cpsEdit_step(&tone, 0, false) == CPS_EDIT_TONE_COUNT - 1);

    cpsEdit_format(&choice, 1, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "B");
    cpsEdit_format(&freq, 145500000, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "145.500");
    cpsEdit_format(&freq, 433412500, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "433.4125");
    cpsEdit_format(&tone, 0, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "Off");
    cpsEdit_format(&tone, 1, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "67.0");
    cpsEdit_format(&tone, 1 + CTCSS_FREQ_NUM, buf, sizeof(buf));
    REQUIRE(std::string(buf) == "D023N");

    freq_t f = 173995000;
    REQUIRE(cpsEdit_stepFreq(&f, 12500, true, BANDS, BAND_COUNT) == -ERANGE);
    REQUIRE(f == 173995000);
    REQUIRE(cpsEdit_stepFreq(&f, 12500, false, BANDS, BAND_COUNT) == 0);
    REQUIRE(f == 173982500);
}

TEST_CASE("Codeplug edit tone values round trip", "[cps][edit]")
{
    for (uint32_t value = 0; value < CPS_EDIT_TONE_COUNT; value++) {
        bool enabled;
        uint8_t type;
        uint8_t index;

        cpsEdit_toneSet(value, &enabled, &type, &index);
        REQUIRE(enabled == (value != 0));
        REQUIRE(cpsEdit_toneValue(enabled, type, index) == value);
    }

    REQUIRE(cpsEdit_toneValue(true, TONE_DCS_INV, 0)
            == 1 + CTCSS_FREQ_NUM + DCS_CODE_NUM);
    REQUIRE(cpsEdit_toneValue(false, TONE_CTCSS, 5) == 0);
}

TEST_CASE("Codeplug edit list operations", "[cps][edit]")
{
    uint32_t list[4] = { 10, 20 };
    uint16_t count = 2;

    REQUIRE(cpsEdit_listInsert(list, &count, 4, 1, 15) == 0);
    REQUIRE(cpsEdit_listInsert(list, &count, 4, 3, 20) == 0);
    REQUIRE(count == 4);
    REQUIRE(cpsEdit_listInsert(list, &count, 4, 0, 1) == -ENOSPC);
    REQUIRE(list[1] == 15);

    REQUIRE(cpsEdit_listMove(list, count, 0, true) == 0);
    REQUIRE(cpsEdit_listMove(list, count, 1, true) == 0);
    REQUIRE(list[0] == 15);
    REQUIRE(list[1] == 10);
    REQUIRE(cpsEdit_listMove(list, count, 3, false) == 3);

    REQUIRE(cpsEdit_listDrop(list, &count, 20) == 2);
    REQUIRE(count == 2);
    cpsEdit_listRemove(list, &count, 0);
    REQUIRE(count == 1);
    REQUIRE(list[0] == 10);
}

TEST_CASE("Codeplug file grows on the radio", "[cps][edit]")
{
    setup();
    REQUIRE(cpsFs_create() == 0);
    REQUIRE(cpsFs_create() == -EEXIST);

    struct cpsSlots slots;
    REQUIRE(cpsFs_slots(&slots) == 0);
    REQUIRE(slots.channels == 0);

    // Two zones, then channels and a contact inserted before them
    const uint32_t zoneA[] = { 0, 1 };
    const uint32_t zoneB[] = { 1 };
    bankHdr_t hdr = makeZone("Zone A", 2);
    REQUIRE(cpsFs_writeBank(&hdr, zoneA, 0) == 0);
    hdr = makeZone("Zone B", 1);
    REQUIRE(cpsFs_writeBank(&hdr, zoneB, 1) == 0);
    REQUIRE(cpsFs_writeBank(&hdr, zoneB, 3) == -ENOENT);
    REQUIRE(cpsFs_readBankHeader(&hdr, 0) == 0);
    REQUIRE(cpsFs_readBankHeader(&hdr, 1) == 0);

    channel_t ch = makeChannel("One", 145500000);
    REQUIRE(cpsFs_writeChannel(&ch, 0) == 0);
    REQUIRE(cpsFs_readChannel(&ch, 0) == 0);
    REQUIRE(cpsFs_readBankHeader(&hdr, 1) == 0);
    ch = makeChannel("Two", 433500000);
    REQUIRE(cpsFs_writeChannel(&ch, 1) == 0);
    REQUIRE(cpsFs_writeChannel(&ch, 5) == -ENOENT);

    contact_t ct = {};
    strcpy(ct.name, "TG 9");
    ct.mode = OPMODE_DMR;
    ct.info.dmr.id = 9;
    REQUIRE(cpsFs_writeContact(&ct, 0) == 0);

    REQUIRE(cpsFs_slots(&slots) == 0);
    REQUIRE(slots.contacts == 1);
    REQUIRE(slots.channels == 2);
    REQUIRE(slots.banks == 2);

    REQUIRE(cpsFs_readChannel(&ch, 0) == 0);
    REQUIRE(cpsFs_readBankHeader(&hdr, 1) == 0);
    REQUIRE(std::string(ch.name) == "One");
    REQUIRE(cpsFs_readChannel(&ch, 1) == 0);
    REQUIRE(std::string(ch.name) == "Two");
    REQUIRE(cpsFs_readContact(&ct, 0) == 0);
    REQUIRE(ct.info.dmr.id == 9);

    // Zone A grows past its room: Zone B moves and stays whole
    const uint32_t bigger[] = { 1, 0, 1, 0, 1 };
    hdr = makeZone("Zone A", 5);
    REQUIRE(cpsFs_writeBank(&hdr, bigger, 0) == 0);

    REQUIRE(cpsFs_readBankHeader(&hdr, 0) == 0);
    REQUIRE(hdr.ch_count == 5);
    REQUIRE(cpsFs_readBankData(0, 4) == 1);
    REQUIRE(cpsFs_readBankHeader(&hdr, 1) == 0);
    REQUIRE(std::string(hdr.name) == "Zone B");
    REQUIRE(hdr.ch_count == 1);
    REQUIRE(cpsFs_readBankData(1, 0) == 1);
}

TEST_CASE("Scan lists are stored apart from the codeplug", "[cps][scan]")
{
    setup();
    uint32_t got[SCAN_LIST_MAX + 1];
    const uint32_t list[] = { 4, 0, 65534 };

    // No file yet
    REQUIRE(scanList_read(1, got, SCAN_LIST_MAX) == -ENOENT);
    REQUIRE(scanList_dropChannel(0) == 0);

    // List 2 leaves an empty list 1
    REQUIRE(scanList_write(2, list, 3) == 0);
    REQUIRE(scanList_read(0, got, SCAN_LIST_MAX) == -ENOENT);
    REQUIRE(scanList_read(1, got, SCAN_LIST_MAX) == 0);
    REQUIRE(scanList_read(2, got, SCAN_LIST_MAX) == 3);
    REQUIRE(memcmp(got, list, sizeof(list)) == 0);
    REQUIRE(scanList_read(2, got, 1) == 1);
    REQUIRE(scanList_read(3, got, SCAN_LIST_MAX) == -ENOENT);

    // A deleted channel leaves every list
    REQUIRE(scanList_write(3, list, 1) == 0);
    REQUIRE(scanList_dropChannel(4) == 0);
    REQUIRE(scanList_read(2, got, SCAN_LIST_MAX) == 2);
    REQUIRE(got[0] == 0);
    REQUIRE(got[1] == 65534);
    REQUIRE(scanList_read(3, got, SCAN_LIST_MAX) == 0);

    // A full list, and what is refused
    for (uint32_t i = 0; i <= SCAN_LIST_MAX; i++)
        got[i] = i;
    REQUIRE(scanList_write(1, got, SCAN_LIST_MAX) == 0);
    REQUIRE(scanList_read(1, got, SCAN_LIST_MAX) == SCAN_LIST_MAX);
    REQUIRE(scanList_write(1, got, SCAN_LIST_MAX + 1) == -ENOSPC);
    REQUIRE(scanList_write(0, got, 1) == -EINVAL);
    got[0] = 65535;
    REQUIRE(scanList_write(1, got, 1) == -EINVAL);
}

TEST_CASE("Codeplug edit creates and deletes records", "[cps][edit]")
{
    setup();

    REQUIRE(cpsEdit_freeSlot(CPS_KIND_CHANNEL) == 0);
    REQUIRE(cps_writeChannel(makeChannel("One", 145500000), 0) == 0);
    REQUIRE(cpsEdit_freeSlot(CPS_KIND_CHANNEL) == 1);
    REQUIRE(cps_writeChannel(makeChannel("Two", 433500000), 1) == 0);
    REQUIRE(cpsEdit_end(CPS_KIND_CHANNEL, 256) == 2);

    const uint32_t members[] = { 0, 1 };
    bankHdr_t hdr = makeZone("Zone", 2);
    REQUIRE(cpsEdit_freeSlot(CPS_KIND_ZONE) == 0);
    REQUIRE(cps_writeBank(&hdr, members, 0) == 0);

    // A deleted channel leaves the zone; its slot is the next free one
    REQUIRE(cpsEdit_delete(CPS_KIND_CHANNEL, 0) == 0);
    REQUIRE_FALSE(cpsEdit_used(CPS_KIND_CHANNEL, 0));
    REQUIRE(cpsEdit_end(CPS_KIND_CHANNEL, 256) == 2);
    REQUIRE(cpsEdit_freeSlot(CPS_KIND_CHANNEL) == 0);

    uint32_t list[CPS_EDIT_ZONE_MAX];
    REQUIRE(cpsEdit_readZone(0, &hdr, list, CPS_EDIT_ZONE_MAX) == 0);
    REQUIRE(hdr.ch_count == 1);
    REQUIRE(list[0] == 1);

    REQUIRE(cpsEdit_delete(CPS_KIND_CHANNEL, 1) == 0);
    REQUIRE(cpsEdit_end(CPS_KIND_CHANNEL, 256) == 0);
}

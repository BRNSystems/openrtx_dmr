/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cerrno>
#include <cstring>

extern "C" {
#include "interfaces/cps_io.h"
}

TEST_CASE("CPS initialization and read-back", "[cps]")
{
    int err = cps_create("/tmp/test1.rtxc");
    REQUIRE(err == 0);
    err = cps_open("/tmp/test1.rtxc");
    REQUIRE(err == 0);
}

TEST_CASE("CPS contact insertion and ordering", "[cps]")
{
    cps_create("/tmp/test2.rtxc");
    cps_open("/tmp/test2.rtxc");

    contact_t c1 = { "Test contact 1", 0, { { 0 } } };
    contact_t c2 = { "Test contact 2", 0, { { 0 } } };
    contact_t c3 = { "Test contact 3", 0, { { 0 } } };
    contact_t c4 = { "Test contact 4", 0, { { 0 } } };
    cps_insertContact(c1, 0);
    cps_insertContact(c2, 0);
    cps_insertContact(c3, 0);
    cps_insertContact(c4, 1);

    contact_t c = { 0 };
    cps_readContact(&c, 0);
    REQUIRE(strncmp(c3.name, c.name, 32L) == 0);
    cps_readContact(&c, 1);
    REQUIRE(strncmp(c4.name, c.name, 32L) == 0);
    cps_readContact(&c, 2);
    REQUIRE(strncmp(c2.name, c.name, 32L) == 0);
    cps_readContact(&c, 3);
    REQUIRE(strncmp(c1.name, c.name, 32L) == 0);

    cps_close();
}

TEST_CASE("CPS channel insertion and ordering", "[cps]")
{
    cps_create("/tmp/test3.rtxc");
    cps_open("/tmp/test3.rtxc");

    channel_t c1 = { 0,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 1",
                     "", { 0 }, { { 0 } } };
    channel_t c2 = { 0,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 2",
                     "", { 0 }, { { 0 } } };
    channel_t c3 = { 0,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 3",
                     "", { 0 }, { { 0 } } };
    channel_t c4 = { 0,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 4",
                     "", { 0 }, { { 0 } } };
    cps_insertChannel(c1, 0);
    cps_insertChannel(c2, 0);
    cps_insertChannel(c3, 0);
    cps_insertChannel(c4, 1);

    channel_t c = { 0 };
    cps_readChannel(&c, 0);
    REQUIRE(strncmp(c3.name, c.name, 32L) == 0);
    cps_readChannel(&c, 1);
    REQUIRE(strncmp(c4.name, c.name, 32L) == 0);
    cps_readChannel(&c, 2);
    REQUIRE(strncmp(c2.name, c.name, 32L) == 0);
    cps_readChannel(&c, 3);
    REQUIRE(strncmp(c1.name, c.name, 32L) == 0);

    cps_close();
}

TEST_CASE("CPS contact index fix on insertion", "[cps][!mayfail]")
{
    cps_create("/tmp/test4.rtxc");
    cps_open("/tmp/test4.rtxc");

    contact_t ct1 = { "Test contact 1", 0, { { 0 } } };
    contact_t ct2 = { "Test contact 2", 0, { { 0 } } };
    channel_t ch1 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 1",
                      "", { 0 }, { { 0 } } };
    cps_insertContact(ct1, 0);
    cps_insertChannel(ch1, 0);
    cps_insertContact(ct2, 0);

    channel_t c = { 0 };
    cps_readChannel(&c, 0);
    REQUIRE(c.m17.contact_index == 1);

    cps_close();
}

TEST_CASE("CPS complex codeplug creation", "[cps]")
{
    cps_create("/tmp/test5.rtxc");
    cps_open("/tmp/test5.rtxc");

    contact_t ct1 = { "Test contact 1", 0, { { 0 } } };
    contact_t ct2 = { "Test contact 2", 0, { { 0 } } };
    channel_t ch1 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 1",
                      "", { 0 }, { { 0 } } };
    channel_t ch2 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 2",
                      "", { 0 }, { { 0 } } };
    channel_t ch3 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 3",
                      "", { 0 }, { { 0 } } };
    channel_t ch4 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 4",
                      "", { 0 }, { { 0 } } };
    channel_t ch5 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 5",
                      "", { 0 }, { { 0 } } };
    bankHdr_t b1 = { "Test Bank 1", 0 };
    bankHdr_t b2 = { "Test Bank 2", 0 };
    cps_insertContact(ct2, 0);
    cps_insertContact(ct1, 0);
    cps_insertChannel(ch1, 0);
    cps_insertChannel(ch2, 1);
    cps_insertChannel(ch3, 2);
    cps_insertChannel(ch4, 3);
    cps_insertChannel(ch5, 4);
    cps_insertBankHeader(b2, 0);
    cps_insertBankHeader(b1, 0);
    cps_insertBankData(0, 0, 0);
    cps_insertBankData(1, 0, 1);
    cps_insertBankData(2, 1, 0);
    cps_insertBankData(3, 1, 1);
    cps_insertBankData(4, 1, 2);

    cps_close();
}

TEST_CASE("CPS out-of-order codeplug creation", "[cps]")
{
    cps_create("/tmp/test6.rtxc");
    cps_open("/tmp/test6.rtxc");

    contact_t ct1 = { "Test contact 1", 0, { { 0 } } };
    contact_t ct2 = { "Test contact 2", 0, { { 0 } } };
    channel_t ch1 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 1",
                      "", { 0 }, { { 0 } } };
    channel_t ch2 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 2",
                      "", { 0 }, { { 0 } } };
    channel_t ch3 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 3",
                      "", { 0 }, { { 0 } } };
    channel_t ch4 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 4",
                      "", { 0 }, { { 0 } } };
    channel_t ch5 = { 2,  0,     0,        0, 0, 0, 0, 0, 0, "Test channel 5",
                      "", { 0 }, { { 0 } } };
    bankHdr_t b1 = { "Test Bank 1", 0 };
    bankHdr_t b2 = { "Test Bank 2", 0 };
    cps_insertContact(ct1, 0);
    cps_insertContact(ct2, 1);
    cps_insertBankHeader(b1, 0);
    cps_insertBankHeader(b2, 1);
    cps_insertChannel(ch5, 0);
    cps_insertBankData(0, 1, 0);
    cps_insertChannel(ch4, 0);
    cps_insertBankData(0, 1, 0);
    cps_insertChannel(ch3, 0);
    cps_insertBankData(0, 1, 0);
    cps_insertChannel(ch2, 0);
    cps_insertBankData(0, 0, 0);
    cps_insertChannel(ch1, 0);
    cps_insertBankData(0, 0, 0);

    cps_close();
}

TEST_CASE("CPS bank overwrite", "[cps]")
{
    cps_create("/tmp/test6.rtxc");
    cps_open("/tmp/test6.rtxc");

    bankHdr_t b1 = { "Bank 1", 0 };
    bankHdr_t b2 = { "Bank 2", 0 };
    REQUIRE(cps_insertBankHeader(b1, 0) == 0);
    REQUIRE(cps_insertBankHeader(b2, 1) == 0);
    REQUIRE(cps_insertBankData(7, 0, 0) == 0);
    REQUIRE(cps_insertBankData(8, 1, 0) == 0);

    // The second bank's header is renamed, nothing else moves
    bankHdr_t renamed = { "Renamed", 1 };
    REQUIRE(cps_writeBankHeader(renamed, 1) == 0);
    REQUIRE(cps_writeBankData(9, 1, 0) == 0);
    REQUIRE(cps_writeBankData(9, 2, 0) == -1);

    bankHdr_t b = {};
    REQUIRE(cps_readBankHeader(&b, 0) == 0);
    REQUIRE(strcmp(b.name, "Bank 1") == 0);
    REQUIRE(cps_readBankHeader(&b, 1) == 0);
    REQUIRE(strcmp(b.name, "Renamed") == 0);
    REQUIRE(b.ch_count == 1);
    REQUIRE(cps_readBankData(0, 0) == 7);
    REQUIRE(cps_readBankData(1, 0) == 9);

    cps_close();
}

TEST_CASE("CPS contact timeslot in the padding", "[cps]")
{
    contact_t ct = {};
    ct.mode = OPMODE_DMR;
    REQUIRE(sizeof(contact_t) == 39);
    REQUIRE(cps_contactSlot(&ct) == 0);

    ct.info.dmr.contactType = PRIVATE;
    ct.info.dmr.rx_tone = 1;
    for (uint8_t slot = 0; slot <= 2; slot++) {
        cps_setContactSlot(&ct, slot);
        REQUIRE(cps_contactSlot(&ct) == slot);
        REQUIRE(ct.info.dmr.contactType == PRIVATE);
        REQUIRE(ct.info.dmr.rx_tone == 1);
    }

    // What lay in memory when an old codeplug was migrated: zeros, ones,
    // the fills of a stack, text, addresses
    uint8_t *flags = reinterpret_cast<uint8_t *>(&ct.info) + 4;
    for (unsigned junk = 0; junk < 0x90; junk++) {
        *flags = junk;
        REQUIRE(cps_contactSlot(&ct) == 0);
    }
    for (const uint8_t junk : { 0xAA, 0xBB, 0xFF, 0xFE, 0xE0 }) {
        *flags = junk;
        REQUIRE(cps_contactSlot(&ct) == 0);
    }

    // The address of an M17 contact lies there
    cps_setContactSlot(&ct, 2);
    ct.mode = OPMODE_M17;
    REQUIRE(cps_contactSlot(&ct) == 0);
}

TEST_CASE("CPS slots and whole bank writes", "[cps]")
{
    cps_create("/tmp/test7.rtxc");
    cps_open("/tmp/test7.rtxc");

    bankHdr_t b1 = { "Bank 1", 0 };
    bankHdr_t b2 = { "Bank 2", 0 };
    REQUIRE(cps_insertBankHeader(b1, 0) == 0);
    REQUIRE(cps_insertBankHeader(b2, 1) == 0);
    REQUIRE(cps_insertBankData(5, 1, 0) == 0);

    struct cpsSlots slots;
    REQUIRE(cps_slots(&slots) == 0);
    REQUIRE(slots.contacts == 0);
    REQUIRE(slots.channels == 0);
    REQUIRE(slots.banks == 2);

    // The first bank grows, then shrinks; the second stays
    bankHdr_t grown = { "Grown", 3 };
    const uint32_t list[] = { 4, 3, 2 };
    REQUIRE(cps_writeBank(&grown, list, 0) == 0);
    bankHdr_t b = {};
    REQUIRE(cps_readBankHeader(&b, 0) == 0);
    REQUIRE(strcmp(b.name, "Grown") == 0);
    REQUIRE(b.ch_count == 3);
    REQUIRE(cps_readBankData(0, 0) == 4);
    REQUIRE(cps_readBankData(0, 2) == 2);
    REQUIRE(cps_readBankData(1, 0) == 5);

    bankHdr_t shrunk = { "Shrunk", 1 };
    REQUIRE(cps_writeBank(&shrunk, list + 2, 0) == 0);
    REQUIRE(cps_readBankHeader(&b, 0) == 0);
    REQUIRE(b.ch_count == 1);
    REQUIRE(cps_readBankData(0, 0) == 2);
    REQUIRE(cps_readBankData(0, 1) == -1);
    REQUIRE(cps_readBankData(1, 0) == 5);
    REQUIRE(cps_writeBank(&shrunk, list, 3) == -ENOENT);

    cps_close();
}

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

#include "core/hostlink.h"
#include "core/hostlink_cps.h"
#include "core/utils.h"
#include "interfaces/cps_io.h"

/*
 * HOSTLINK_CMD_CPS_READ on the Linux codeplug driver (cps_io_libc.c), on a
 * codeplug file made here: two contacts, three channels, one zone.
 */
static constexpr size_t CONTACT_STRIDE = 1 + sizeof(contact_t);
static constexpr size_t CHANNEL_STRIDE = 1 + sizeof(channel_t);

static void makeCodeplug()
{
    char dir[] = "/tmp/hostlink_cps_test_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);

    std::string path = std::string(dir) + "/test.rtxc";
    REQUIRE(cps_create((char *)path.c_str()) == 0);
    REQUIRE(cps_open((char *)path.c_str()) == 0);

    contact_t contact = {};
    strcpy(contact.name, "Second");
    REQUIRE(cps_insertContact(contact, 0) == 0);
    strcpy(contact.name, "First");
    contact.info.dmr.id = 2308;
    REQUIRE(cps_insertContact(contact, 0) == 0);

    for (int i = 0; i < 3; i++) {
        channel_t channel = {};
        snprintf(channel.name, sizeof(channel.name), "Ch %d", i);
        channel.rx_frequency = 430000000 + i;
        REQUIRE(cps_insertChannel(channel, i) == 0);
    }

    bankHdr_t bank = {};
    strcpy(bank.name, "Zone");
    REQUIRE(cps_insertBankHeader(bank, 0) == 0);
    REQUIRE(cps_insertBankData(2, 0, 0) == 0);
    REQUIRE(cps_insertBankData(0, 0, 1) == 0);
}

static int cpsRead(uint8_t kind, uint16_t first, std::vector<uint8_t> &resp)
{
    uint8_t arg[] = { kind, (uint8_t)(first & 0xFF), (uint8_t)(first >> 8) };
    size_t len = 0;

    resp.assign(HOSTLINK_CPS_READ_MAX, 0xAA);
    int ret = hostlink_cpsRead(arg, sizeof(arg), resp.data(), &len);
    resp.resize(len);
    return ret;
}

TEST_CASE("Host link codeplug read", "[hostlink][cps]")
{
    makeCodeplug();
    std::vector<uint8_t> resp;

    SECTION("Contacts, then unused slots")
    {
        REQUIRE(cpsRead(HOSTLINK_CPS_CONTACT, 0, resp) == 0);
        size_t count = resp[0];
        REQUIRE(count == (HOSTLINK_CPS_READ_MAX - 1) / CONTACT_STRIDE);
        REQUIRE(resp.size() == 1 + count * CONTACT_STRIDE);

        contact_t contact;
        REQUIRE(resp[1] == 1);
        memcpy(&contact, &resp[2], sizeof(contact));
        REQUIRE(strcmp(contact.name, "First") == 0);
        REQUIRE(contact.info.dmr.id == 2308);
        REQUIRE(resp[1 + CONTACT_STRIDE] == 1);
        REQUIRE(resp[1 + 2 * CONTACT_STRIDE] == 0);
        for (size_t i = 0; i < sizeof(contact_t); i++)
            REQUIRE(resp[2 + 2 * CONTACT_STRIDE + i] == 0);
    }

    SECTION("Channels from an index")
    {
        REQUIRE(cpsRead(HOSTLINK_CPS_CHANNEL, 1, resp) == 0);
        channel_t channel;
        REQUIRE(resp[1] == 1);
        memcpy(&channel, &resp[2], sizeof(channel));
        REQUIRE(strcmp(channel.name, "Ch 1") == 0);
        REQUIRE(resp[1 + CHANNEL_STRIDE] == 1);
        REQUIRE(resp[1 + 2 * CHANNEL_STRIDE] == 0);
    }

    SECTION("A zone, one per response")
    {
        REQUIRE(cpsRead(HOSTLINK_CPS_ZONE, 0, resp) == 0);
        REQUIRE(resp[0] == 1);
        REQUIRE(resp[1] == 1);

        bankHdr_t bank;
        memcpy(&bank, &resp[2], sizeof(bank));
        REQUIRE(strcmp(bank.name, "Zone") == 0);
        REQUIRE(bank.ch_count == 2);
        const uint8_t *list = &resp[2 + sizeof(bank)];
        REQUIRE(getLe32(list) == 2);
        REQUIRE(getLe32(list + 4) == 0);
        REQUIRE(getLe32(list + 8) == 0xFFFFFFFF);

        REQUIRE(cpsRead(HOSTLINK_CPS_ZONE, 1, resp) == 0);
        REQUIRE(resp[0] == 1);
        REQUIRE(resp[1] == 0);
    }

    SECTION("Refusals")
    {
        uint8_t shortArg[] = { HOSTLINK_CPS_CHANNEL, 0 };
        size_t len;
        REQUIRE(hostlink_cpsRead(shortArg, sizeof(shortArg), resp.data(), &len)
                == -EINVAL);
        // The Linux target has no DMR RX group lists
        REQUIRE(cpsRead(HOSTLINK_CPS_RXGROUP, 1, resp) == -ENOTSUP);
        REQUIRE(cpsRead(0, 0, resp) == -ENOTSUP);
    }

    cps_close();
}

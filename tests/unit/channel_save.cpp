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
#include <string>

extern "C" {
#include "core/cps.h"
#include "interfaces/cps_io.h"
#include "rtx/rtx.h"
}
#include "core/channel_save.h"
#include "core/cps_edit.h"
#include "core/dmr_call.h"
#include "core/state.h"
#include "core/tx_power.h"

/*
 * A new, empty codeplug in a file of the emulator.
 */
static void setup()
{
    static bool opened = false;
    char dir[] = "/tmp/channel_save_test_XXXXXX";
    REQUIRE(mkdtemp(dir) != nullptr);
    std::string path = std::string(dir) + "/test.rtxc";
    if (opened)
        cps_close();
    opened = true;
    REQUIRE(cps_create(const_cast<char *>(path.c_str())) == 0);
    REQUIRE(cps_open(const_cast<char *>(path.c_str())) == 0);
}

static channel_t makeChannel(const char *name, const freq_t freq)
{
    channel_t ch = {};
    strcpy(ch.name, name);
    ch.mode = OPMODE_FM;
    ch.rx_frequency = freq;
    ch.tx_frequency = freq;
    return ch;
}

TEST_CASE("What is tuned becomes a channel", "[cps][save]")
{
    setup();
    state.channel = makeChannel("Old name", 145500000);
    state.channel.fm.txToneEn = 1;
    state.channel.fm.txTone = 8;

    channel_t ch;
    channelSave_tuned(&ch);
#ifdef CONFIG_MASTER_TX_POWER
    REQUIRE(ch.power == tx_power_level_mw(state.settings.masterTxPowerLevel));
#endif
    channelSave_name(&ch);
    REQUIRE(std::string(ch.name) == "145.500");
    const int first = channelSave_store(&ch);
    REQUIRE(first >= 0);

    // The same again gets another name and slot
    channelSave_name(&ch);
    REQUIRE(std::string(ch.name) == "145.500 2");
    const int second = channelSave_store(&ch);
    REQUIRE(second >= 0);
    REQUIRE(second != first);

    channel_t back;
    REQUIRE(cps_readChannel(&back, second) == 0);
    REQUIRE(back.rx_frequency == 145500000);
    REQUIRE(back.fm.txToneEn == 1);
    REQUIRE(back.fm.txTone == 8);

    // A DMR channel, called in the timeslot of the target set for it
    state.channel = makeChannel("", 438812500);
    state.channel.mode = OPMODE_DMR;
    cps_setDmrDefaults(&state.channel);
    const struct dmrCallTarget target = { 91, false, 2 };
    REQUIRE(dmrCall_setQuick(&state.channel, &target) == 0);
    channelSave_tuned(&ch);
    dmrCall_clearQuick();
    REQUIRE(ch.dmr.dmr_timeslot == 2);
    channelSave_name(&ch);
    REQUIRE(std::string(ch.name) == "438.8125 DMR");

    // Names stay within what TYT stores
    ch.mode = OPMODE_POCSAG;
    ch.rx_frequency = 438812345;
    channelSave_name(&ch);
    REQUIRE(strlen(ch.name) <= CPS_EDIT_NAME_MAX);

    // Zones: at the end, until it is full
    bankHdr_t hdr = {};
    strcpy(hdr.name, "Saved");
    hdr.ch_count = 1;
    const uint32_t member = (uint32_t)first;
    const int zone = cpsEdit_freeSlot(CPS_KIND_ZONE);
    REQUIRE(cps_writeBank(&hdr, &member, zone) == 0);
    REQUIRE(channelSave_addToZone(zone, second) == 0);
    REQUIRE(cps_readBankHeader(&hdr, zone) == 0);
    REQUIRE(hdr.ch_count == 2);
    REQUIRE(cps_readBankData(zone, 1) == second);
    for (int i = 2; i < CPS_EDIT_ZONE_MAX; i++)
        REQUIRE(channelSave_addToZone(zone, second) == 0);
    REQUIRE(channelSave_addToZone(zone, second) == -ENOSPC);
    REQUIRE(channelSave_addToZone(999, second) < 0);
}

TEST_CASE("Records are found by part of the name", "[cps][find]")
{
    setup();
    const int slot = cpsEdit_freeSlot(CPS_KIND_CHANNEL);
    REQUIRE(cps_writeChannel(makeChannel("Praha Zizkov", 438700000), slot)
            == 0);
    struct cpsMatch match = {};
    match.text = "zizk";
    uint16_t pos = 0;
    REQUIRE(cps_find(CPS_TABLE_CHANNELS, &match, &pos, UINT16_MAX) == slot);
    REQUIRE(pos == slot + 1);
    REQUIRE(cps_find(CPS_TABLE_CHANNELS, &match, &pos, UINT16_MAX) == -ENOENT);
}

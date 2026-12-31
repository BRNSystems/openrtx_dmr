/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cerrno>
#include <cstring>
#include <string>

#include "relay_radio.hpp"

#include "core/parrot.h"

static constexpr uint32_t OTHER = 2308094;
static constexpr uint32_t THIRD = 2308095;

struct Parrot : RelayRadio {
    Parrot()
    {
        state.settings.parrot = RELAY_ALWAYS;
        state.settings.parrotPause = PARROT_PAUSE_1S;
        run = [](const uint32_t t) { parrot_run(t); };
        pass(100);
    }

    ~Parrot()
    {
        state.settings.parrot = RELAY_OFF;
        transmitting = false;
        pass(100);
    }

    /// Another station speaks, in the mode of the channel.
    void hear(const uint32_t ms, const uint32_t source = 0,
              const uint8_t flags = REC_FLAG_RX)
    {
        struct recorderOver over = {};

        busy = true;
        pass(ms);
        busy = false;
        over.ms = ms;
        over.call.mode = state.channel.mode;
        over.call.flags = flags;
        over.call.srcId = source;
        over.call.dstId = 91;
        strcpy(over.path, "/rec/over");
        overs.push_back(over);
        sendMs = ms;
        pass(RECORDER_OVER_GAP_MS);
    }

    void useDmr()
    {
        state.channel.mode = OPMODE_DMR;
        status.dmrCallId = 91;
    }
};

TEST_CASE("The parrot repeats an over once", "[parrot]")
{
    Parrot p;

    p.hear(5000);
    p.pass(60000);
    REQUIRE(p.sent.size() == 1);
    REQUIRE(p.sent[0] == "/rec/over");
    REQUIRE(p.onAir == 5000);
}

TEST_CASE("The parrot waits for a quiet channel", "[parrot]")
{
    Parrot p;

    p.hear(5000);
    p.busy = true;
    p.pass(10000);
    REQUIRE(p.sent.empty());
    p.busy = false;
    p.pass(1000);
    REQUIRE(p.sent.size() == 1);
}

TEST_CASE("An over that waited too long is dropped", "[parrot]")
{
    Parrot p;

    p.hear(5000);
    p.busy = true;
    p.pass(31000);
    p.busy = false;
    p.pass(60000);
    REQUIRE(p.sent.empty());
}

TEST_CASE("Nothing is keyed while TX is inhibited", "[parrot]")
{
    Parrot p;
    const int inhibit = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8);
    const bool after = GENERATE(false, true);
    CAPTURE(inhibit, after);

    if (after)
        p.hear(5000);
    switch (inhibit) {
        case 0:
            state.channel.rx_only = true;
            break;
        case 1:
            state.txDisable = true;
            break;
        case 2:
            state.uiTxDisable = true;
            break;
        case 3:
            p.status.txDisable = 1;
            break;
        case 4:
            p.status.uiTxDisable = 1;
            break;
        case 5:
            p.status.txRepliesOnly = 1;
            break;
        case 6:
            state.scopeActive = true;
            break;
        case 7:
            state.scanReport.state = 1;
            break;
        default:
            state.settings.dualWatch = 1;
            break;
    }
    if (!after)
        p.hear(5000);
    p.pass(10000);
    REQUIRE(p.sent.empty());
    REQUIRE(p.onAir == 0);

    // Nor later: what was heard meanwhile is gone
    state.channel.rx_only = false;
    state.txDisable = false;
    state.uiTxDisable = false;
    state.scopeActive = false;
    state.scanReport.state = 0;
    state.settings.dualWatch = 0;
    memset(&p.status, 0, sizeof(p.status));
    p.pass(60000);
    REQUIRE(p.sent.empty());
}

TEST_CASE("An inhibit ends a repetition that runs", "[parrot]")
{
    Parrot p;

    p.hear(20000);
    p.pass(5000);
    REQUIRE(p.transmitting);
    SECTION("TX disabled")
    {
        state.txDisable = true;
    }
    SECTION("Another screen")
    {
        p.status.uiTxDisable = 1;
    }
    p.pass(2 * RelayRadio::STEP_MS);
    REQUIRE_FALSE(p.transmitting);
    REQUIRE(p.sent.size() == 1);
}

TEST_CASE("The parrot is off by default and after the power-on", "[parrot]")
{
    Parrot p;

    REQUIRE(default_settings.parrot == RELAY_OFF);
    state.settings.parrot = RELAY_ONCE;
    parrot_init();
    REQUIRE(state.settings.parrot == RELAY_OFF);
    p.hear(5000);
    p.pass(60000);
    REQUIRE(p.sent.empty());

    state.settings.parrot = RELAY_ALWAYS;
    parrot_init();
    REQUIRE(state.settings.parrot == RELAY_ALWAYS);
}

TEST_CASE("Turned off, the parrot ends its transmission", "[parrot]")
{
    Parrot p;

    p.hear(20000);
    p.pass(5000);
    REQUIRE(p.transmitting);
    state.settings.parrot = RELAY_OFF;
    p.pass(100);
    REQUIRE_FALSE(p.transmitting);
}

TEST_CASE("Short overs and private calls are not repeated", "[parrot]")
{
    Parrot p;

    p.hear(800);
    p.useDmr();
    p.hear(5000, OTHER, REC_FLAG_RX | REC_FLAG_PRIVATE);
    p.hear(6000, OTHER, REC_FLAG_RX | REC_FLAG_OWN);
    p.pass(60000);
    REQUIRE(p.sent.empty());
}

TEST_CASE("The parrot does not repeat itself", "[parrot]")
{
    Parrot p;

    p.useDmr();
    p.hear(5000, state.settings.dmr_id);
    p.pass(60000);
    REQUIRE(p.sent.empty());
}

TEST_CASE("DMR overs stay in their talkgroup", "[parrot]")
{
    Parrot p;

    p.useDmr();
    p.status.dmrCallId = 9;
    p.hear(5000, OTHER);
    p.pass(60000);
    REQUIRE(p.sent.empty());
}

TEST_CASE("The repetition of another parrot is not repeated", "[parrot]")
{
    Parrot p;
    const uint8_t mode = GENERATE(OPMODE_FM, OPMODE_DMR);
    const uint32_t user = (mode == OPMODE_FM) ? 0 : OTHER;
    const uint32_t parrot = (mode == OPMODE_FM) ? 0 : THIRD;

    if (mode == OPMODE_DMR)
        p.useDmr();
    state.settings.parrotId = 0;
    p.hear(5000, user);
    SECTION("The other one was faster")
    {
        p.hear(5200, parrot);
        p.pass(60000);
        REQUIRE(p.sent.empty());
    }
    SECTION("The other one repeats what this one sent")
    {
        p.pass(9000);
        REQUIRE(p.sent.size() == 1);
        p.hear(4800, parrot);
        p.pass(60000);
        REQUIRE(p.sent.size() == 1);
    }
}

TEST_CASE("Two parrots do not answer each other for ever", "[parrot]")
{
    Parrot p;
    size_t before = 0;

    // The other one repeats everything this one sends, a little shorter
    state.settings.parrotId = 0;
    p.hear(5000);
    for (int i = 0; i < 20; i++) {
        p.pass(9000);
        if (p.sent.size() == before)
            break;
        before = p.sent.size();
        p.hear(5000 - (50 * i));
    }
    REQUIRE(p.sent.size() == 1);
}

TEST_CASE("The same station may speak as long again", "[parrot]")
{
    Parrot p;

    p.useDmr();
    p.hear(5000, OTHER);
    p.pass(9000);
    p.hear(5000, OTHER);
    p.pass(9000);
    REQUIRE(p.sent.size() == 2);
}

TEST_CASE("The share of time holds", "[parrot]")
{
    Parrot p;

    // 5 % of five minutes
    state.settings.relayShare = SCRIPT_TX_5_PERCENT;
    state.settings.parrotId = 0;
    for (int i = 0; i < 10; i++) {
        p.hear(3000 + (500 * i));
        p.pass(12000);
    }
    REQUIRE(p.onAir > 0);
    // What the share gives back in the meantime comes on top
    REQUIRE(p.onAir <= (15000 + 10000));
}

TEST_CASE("A repetition ends at the longest transmission", "[parrot]")
{
    Parrot p;

    state.settings.relayTime = SCRIPT_TX_5S;
    p.hear(5000);
    p.sendMs = 60000;
    p.pass(20000);
    REQUIRE(p.sent.size() == 1);
    REQUIRE_FALSE(p.transmitting);
    REQUIRE(p.onAir <= 5000 + (3 * RelayRadio::STEP_MS));
}

TEST_CASE("The callsign follows in FM every ten minutes", "[parrot]")
{
    Parrot p;
    size_t ids = 0;

    state.settings.parrotId = 1;
    for (int i = 0; i < 40; i++) {
        p.hear(3000 + (1000 * (i % 5)));
        p.pass(25000);
    }
    for (const auto &s : p.sent) {
        if (s == "ID:OK1ABC")
            ids++;
    }
    REQUIRE(p.sent[1] == "ID:OK1ABC");
    // 20 minutes
    REQUIRE(ids == 3);

    // Nothing repeated: no more of them
    const size_t all = p.sent.size();
    p.pass(1300000);
    REQUIRE(p.sent.size() <= all + 1);
}

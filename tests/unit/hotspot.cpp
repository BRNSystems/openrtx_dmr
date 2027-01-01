/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <vector>

#include "relay_radio.hpp"

#include "core/hotspot.h"
#include "interfaces/delays.h"

void sleepFor(unsigned int, unsigned int)
{
}

static constexpr uint32_t YSF_MS = 100;

struct Hotspot : RelayRadio {
    Hotspot()
    {
        state.settings.hotspotTx = 1;
        useMode(OPMODE_YSF);
        run = [](const uint32_t t) { hotspot_run(t); };
        REQUIRE(command(HOSTLINK_HOTSPOT_START) == 0);
        pass(500);
    }

    ~Hotspot()
    {
        hotspot_stop();
        transmitting = false;
        pass(100);
    }

    void useMode(const uint8_t mode)
    {
        state.channel.mode = mode;
        status.opMode = mode;
    }

    int command(const uint8_t op)
    {
        return hotspot_command(&op, 1, response, &length);
    }

    int send(const uint8_t type, const size_t bytes, const uint8_t fill = 0)
    {
        std::vector<uint8_t> frame(2 + bytes, fill);
        frame[0] = HOSTLINK_HOTSPOT_SEND;
        frame[1] = type;
        return hotspot_command(frame.data(), frame.size(), response, &length);
    }

    int sendYsf(const uint8_t fill = 0)
    {
        return send(HOTSPOT_YSF_DATA, 120, fill);
    }

    uint8_t flags()
    {
        REQUIRE(command(HOSTLINK_HOTSPOT_STATUS) == 0);
        REQUIRE(length == HOTSPOT_STATUS_BYTES);
        return response[0];
    }

    uint32_t counter(const size_t at)
    {
        flags();
        return response[at] | (response[at + 1] << 8);
    }

    uint8_t response[64];
    size_t length = 0;
    uint8_t data[HOTSPOT_DATA_MAX];
};

TEST_CASE("The hotspot transmits after 200 ms are there", "[hotspot]")
{
    Hotspot h;

    REQUIRE(h.sendYsf(1) == 0);
    h.pass(60);
    REQUIRE_FALSE(hotspot_maySend(&h.status));
    REQUIRE(h.sendYsf(2) == 0);
    h.pass(60);
    REQUIRE(hotspot_maySend(&h.status));
    h.key(60000);
    REQUIRE((h.flags() & HOSTLINK_HOTSPOT_SENDING) != 0);

    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_YSF_DATA);
    REQUIRE(h.data[119] == 1);
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_YSF_DATA);
    REQUIRE(h.data[0] == 2);
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_NONE);
    hotspot_sent(true);
    REQUIRE(h.counter(12) == 2);
    REQUIRE(h.counter(8) == 0);
}

TEST_CASE("A single frame is not kept for ever", "[hotspot]")
{
    Hotspot h;

    REQUIRE(h.sendYsf() == 0);
    h.pass(300);
    REQUIRE(hotspot_maySend(&h.status));
}

TEST_CASE("The hotspot does not transmit without the setting", "[hotspot]")
{
    Hotspot h;
    state.settings.hotspotTx = 0;

    REQUIRE(h.flags() == HOSTLINK_HOTSPOT_STARTED);
    REQUIRE(h.sendYsf() == -EPERM);
}

TEST_CASE("The hotspot refuses what may not be sent", "[hotspot]")
{
    Hotspot h;

    SECTION("TX disabled")
    {
        state.txDisable = true;
        REQUIRE(h.sendYsf() == -EPERM);
    }
    SECTION("Receive only channel")
    {
        state.channel.rx_only = true;
        REQUIRE(h.sendYsf() == -EPERM);
    }
    SECTION("Another mode")
    {
        h.useMode(OPMODE_FM);
        REQUIRE(h.sendYsf() == -EPERM);
        h.useMode(OPMODE_DSTAR);
        REQUIRE(h.sendYsf() == -EPERM);
    }
    SECTION("Not started")
    {
        REQUIRE(h.command(HOSTLINK_HOTSPOT_STOP) == 0);
        REQUIRE(h.sendYsf() == -EPERM);
    }
    SECTION("Wrong frames")
    {
        REQUIRE(h.send(HOTSPOT_YSF_DATA, 119) == -EINVAL);
        REQUIRE(h.send(HOTSPOT_YSF_LOST, 0) == -EINVAL);
        REQUIRE(h.send(0x18, 34) == -EINVAL);
    }
}

TEST_CASE("TX disabled later keeps the hotspot off the air", "[hotspot]")
{
    Hotspot h;

    h.sendYsf();
    h.sendYsf();
    h.pass(60);
    h.status.txDisable = 1;
    REQUIRE_FALSE(hotspot_maySend(&h.status));
}

TEST_CASE("A busy channel makes the hotspot wait, then drop", "[hotspot]")
{
    Hotspot h;

    h.busy = true;
    h.pass(100);
    while (h.sendYsf() == 0) {
    }
    REQUIRE(h.sendYsf() == -EBUSY);
    h.pass(1000);
    REQUIRE_FALSE(hotspot_maySend(&h.status));
    h.pass(1500);
    h.busy = false;
    h.pass(1000);
    REQUIRE_FALSE(hotspot_maySend(&h.status));
    REQUIRE(h.counter(8) == 6);
}

TEST_CASE("The hotspot ends at the longest transmission", "[hotspot]")
{
    Hotspot h;
    state.settings.relayTime = SCRIPT_TX_5S;

    h.sendYsf();
    h.sendYsf();
    h.pass(60);
    REQUIRE(hotspot_maySend(&h.status));
    h.key(60000);

    uint32_t ms = 0;
    while (hotspot_take(h.data, 0) != HOTSPOT_NONE) {
        h.pass(YSF_MS);
        h.sendYsf();
        ms += YSF_MS;
        REQUIRE(ms < 6000);
    }
    REQUIRE(ms >= 4900);
    REQUIRE_FALSE(h.transmitting);
}

TEST_CASE("The share of time holds the hotspot back", "[hotspot]")
{
    Hotspot h;
    state.settings.relayShare = SCRIPT_TX_1_PERCENT; // 3 s of five minutes

    uint32_t ms = 0;
    for (size_t i = 0; i < 8; i++) {
        h.sendYsf();
        h.sendYsf();
        h.pass(400);
        if (!hotspot_maySend(&h.status))
            continue;
        h.key(1000);
        h.pass(1000);
        hotspot_sent(false);
        ms += 1000;
        h.pass(100);
    }
    REQUIRE(ms >= 2000);
    REQUIRE(ms <= 4000);
}

TEST_CASE("D-STAR needs a header, and ends with its end", "[hotspot]")
{
    Hotspot h;
    h.useMode(OPMODE_DSTAR);

    REQUIRE(h.send(HOTSPOT_DSTAR_DATA, 12) == -EINVAL);
    REQUIRE(h.send(HOTSPOT_DSTAR_HEADER, 41, 7) == 0);
    REQUIRE(h.send(HOTSPOT_DSTAR_DATA, 12, 8) == 0);
    REQUIRE(h.send(HOTSPOT_DSTAR_END, 0) == 0);
    REQUIRE(h.send(HOTSPOT_DSTAR_DATA, 12) == -EINVAL);
    REQUIRE(h.send(HOTSPOT_DSTAR_HEADER, 41, 9) == 0);

    h.pass(60);
    REQUIRE(hotspot_maySend(&h.status));
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_DSTAR_HEADER);
    REQUIRE(h.data[40] == 7);
    h.key(100);
    h.pass(60);
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_DSTAR_DATA);
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_DSTAR_END);
    hotspot_sent(true);

    // The next call is not lost with it
    REQUIRE(h.send(HOTSPOT_DSTAR_DATA, 12) == 0);
    h.pass(400);
    REQUIRE(hotspot_maySend(&h.status));
    REQUIRE(hotspot_take(h.data, 0) == HOTSPOT_DSTAR_HEADER);
    REQUIRE(h.data[0] == 9);

    // Cut off: its rest is refused
    hotspot_sent(false);
    REQUIRE(h.send(HOTSPOT_DSTAR_DATA, 12) == -EINVAL);
}

TEST_CASE("Received frames go to the PC in order", "[hotspot]")
{
    Hotspot h;
    uint8_t event[1 + HOTSPOT_DATA_MAX];
    std::vector<uint8_t> frame(HOTSPOT_DATA_MAX, 5);

    REQUIRE(hotspot_event(event) == 0);
    for (size_t round = 0; round < 10; round++) {
        frame[0] = round;
        hotspot_receive(HOTSPOT_YSF_DATA, frame.data());
        hotspot_receive(HOTSPOT_YSF_LOST, nullptr);
        REQUIRE(hotspot_event(event) == 121);
        REQUIRE(event[0] == HOTSPOT_YSF_DATA);
        REQUIRE(event[1] == round);
        REQUIRE(event[120] == 5);
        REQUIRE(hotspot_event(event) == 1);
        REQUIRE(event[0] == HOTSPOT_YSF_LOST);
    }

    for (size_t i = 0; i < 5; i++)
        hotspot_receive(HOTSPOT_YSF_DATA, frame.data());
    REQUIRE(h.counter(4) == 23);
    REQUIRE(h.counter(8) == 2);

    REQUIRE(h.command(HOSTLINK_HOTSPOT_STOP) == 0);
    REQUIRE_FALSE(hotspot_isStarted());
    REQUIRE(hotspot_event(event) == 0);
}

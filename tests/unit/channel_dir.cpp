/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>

#include "core/battery.h"
#include "core/channel_dir.h"
#include "rtx/rtx.h"

static constexpr uint32_t OUTPUT_HZ = 438700000;
static constexpr uint32_t INPUT_HZ = 431100000;

static channel_t repeater()
{
    channel_t ch = {};
    ch.mode = OPMODE_FM;
    ch.rx_frequency = OUTPUT_HZ;
    ch.tx_frequency = INPUT_HZ;
    ch.fm.txToneEn = 1;
    ch.fm.txTone = 8;
    return ch;
}

TEST_CASE("Talkaround and reverse of a repeater channel", "[channel]")
{
    const channel_t stored = repeater();
    channel_t ch = stored;
    REQUIRE(channelDir_get(&ch, &stored) == CHANNEL_DIR_NORMAL);

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_DIRECT) == 0);
    REQUIRE(ch.rx_frequency == OUTPUT_HZ);
    REQUIRE(ch.tx_frequency == OUTPUT_HZ);
    REQUIRE(ch.fm.txToneEn == 1);
    REQUIRE(channelDir_get(&ch, &stored) == CHANNEL_DIR_DIRECT);

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_REVERSE) == 0);
    REQUIRE(ch.rx_frequency == INPUT_HZ);
    REQUIRE(ch.tx_frequency == OUTPUT_HZ);
    REQUIRE(ch.fm.rxToneEn == 1);
    REQUIRE(ch.fm.rxTone == 8);
    REQUIRE(ch.fm.txToneEn == 0);
    REQUIRE(ch.fm.txTone == 8);
    REQUIRE(channelDir_get(&ch, &stored) == CHANNEL_DIR_REVERSE);

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_NORMAL) == 0);
    REQUIRE(ch.rx_frequency == OUTPUT_HZ);
    REQUIRE(ch.tx_frequency == INPUT_HZ);
    REQUIRE(ch.fm.txToneEn == 1);
    REQUIRE(ch.fm.rxToneEn == 0);
}

TEST_CASE("Reverse swaps two different tones", "[channel]")
{
    channel_t stored = repeater();
    stored.fm.rxToneEn = 1;
    stored.fm.rxTone = 12;
    stored.fm.rxToneType = 1;
    channel_t ch = stored;

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_REVERSE) == 0);
    REQUIRE(ch.fm.rxTone == 8);
    REQUIRE(ch.fm.rxToneType == 0);
    REQUIRE(ch.fm.txToneEn == 1);
    REQUIRE(ch.fm.txTone == 12);
    REQUIRE(ch.fm.txToneType == 1);
}

TEST_CASE("A simplex channel has one direction", "[channel]")
{
    channel_t stored = repeater();
    stored.tx_frequency = OUTPUT_HZ;
    channel_t ch = stored;

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_REVERSE) == -EINVAL);
    REQUIRE(channelDir_get(&ch, &stored) == CHANNEL_DIR_NORMAL);
}

TEST_CASE("Another mode keeps its own data", "[channel]")
{
    const channel_t stored = repeater();
    channel_t ch = stored;
    ch.mode = OPMODE_DMR;
    ch.dmr.txColorCode = 5;

    REQUIRE(channelDir_set(&ch, &stored, CHANNEL_DIR_REVERSE) == 0);
    REQUIRE(ch.rx_frequency == INPUT_HZ);
    REQUIRE(ch.dmr.txColorCode == 5);
}

TEST_CASE("Low battery warnings come once on the way down", "[battery]")
{
    uint8_t warned = 0;

    REQUIRE_FALSE(battery_warning(50, &warned));
    REQUIRE(battery_warning(20, &warned));
    REQUIRE_FALSE(battery_warning(19, &warned));
    // A little recovery does not begin again
    REQUIRE_FALSE(battery_warning(22, &warned));
    REQUIRE_FALSE(battery_warning(20, &warned));
    REQUIRE(battery_warning(10, &warned));
    REQUIRE(battery_warning(4, &warned));
    REQUIRE_FALSE(battery_warning(3, &warned));

    // Charged
    REQUIRE_FALSE(battery_warning(80, &warned));
    REQUIRE(battery_warning(18, &warned));

    // Straight to the last one: a single warning
    warned = 0;
    REQUIRE(battery_warning(3, &warned));
    REQUIRE_FALSE(battery_warning(3, &warned));
}

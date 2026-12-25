/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>

#include "drivers/audio/C6000_slots.hpp"

using Fill = C6000Slots::Fill;

static constexpr uint32_t SLOT_MS = 30;

TEST_CASE("C6000 slots: idle start, PA and data from the second interrupt",
          "[c6000][symtx]")
{
    C6000Slots slots;
    slots.reset(0);

    REQUIRE(slots.interrupt(SLOT_MS, true) == Fill::IDLE);
    REQUIRE(slots.half() == 0);
    REQUIRE_FALSE(slots.paAllowed());

    REQUIRE(slots.interrupt(2 * SLOT_MS, true) == Fill::DATA);
    REQUIRE(slots.half() == 1);
    REQUIRE(slots.paAllowed());

    REQUIRE(slots.interrupt(3 * SLOT_MS, true) == Fill::DATA);
    REQUIRE(slots.half() == 0);
    REQUIRE(slots.underruns() == 0);
}

TEST_CASE("C6000 slots: underrun sends idle and is counted",
          "[c6000][symtx]")
{
    C6000Slots slots;
    slots.reset(0);

    for (uint32_t i = 1; i <= 2; i++)
        slots.interrupt(i * SLOT_MS, true);

    REQUIRE(slots.interrupt(3 * SLOT_MS, false) == Fill::IDLE);
    REQUIRE(slots.underruns() == 1);
    REQUIRE(slots.paAllowed());
    REQUIRE(slots.interrupt(4 * SLOT_MS, true) == Fill::DATA);
    REQUIRE_FALSE(slots.finished());
}

TEST_CASE("C6000 slots: stop after the data and one idle slot",
          "[c6000][symtx]")
{
    C6000Slots slots;
    slots.reset(0);

    for (uint32_t i = 1; i <= 2; i++)
        slots.interrupt(i * SLOT_MS, true);

    // Last data half written at interrupt 3, on air in slot 4
    slots.stop();
    REQUIRE(slots.interrupt(3 * SLOT_MS, true) == Fill::DATA);
    REQUIRE(slots.interrupt(4 * SLOT_MS, false) == Fill::IDLE);
    REQUIRE(slots.interrupt(5 * SLOT_MS, false) == Fill::IDLE);
    REQUIRE(slots.paAllowed());
    REQUIRE_FALSE(slots.finished());

    // Idle slot 5 over: PA off at interrupt 6
    REQUIRE(slots.interrupt(6 * SLOT_MS, false) == Fill::NONE);
    REQUIRE(slots.finished());
    REQUIRE_FALSE(slots.paAllowed());
    REQUIRE(slots.underruns() == 0);
    REQUIRE(slots.interrupt(7 * SLOT_MS, false) == Fill::NONE);
}

TEST_CASE("C6000 slots: abort ends at the next interrupt", "[c6000][symtx]")
{
    C6000Slots slots;
    slots.reset(0);

    for (uint32_t i = 1; i <= 4; i++)
        slots.interrupt(i * SLOT_MS, true);

    slots.abort();
    REQUIRE(slots.paAllowed());
    REQUIRE(slots.interrupt(5 * SLOT_MS, true) == Fill::NONE);
    REQUIRE(slots.finished());
    REQUIRE_FALSE(slots.paAllowed());
}

TEST_CASE("C6000 slots: no interrupt for 200 ms ends the session",
          "[c6000][symtx]")
{
    C6000Slots slots;
    slots.reset(1000);

    REQUIRE_FALSE(slots.expire(1000 + C6000Slots::IRQ_TIMEOUT_MS));
    slots.interrupt(1100, true);
    slots.interrupt(1130, true);
    REQUIRE(slots.paAllowed());
    REQUIRE_FALSE(slots.expire(1130 + C6000Slots::IRQ_TIMEOUT_MS));
    REQUIRE(slots.expire(1131 + C6000Slots::IRQ_TIMEOUT_MS));
    REQUIRE(slots.finished());
    REQUIRE_FALSE(slots.paAllowed());
    REQUIRE_FALSE(slots.expire(5000));
}

TEST_CASE("C6000 slots: symbol packing", "[c6000][symtx]")
{
    const int16_t symbols[] = { 3, 1, -1, -3, 0, 0, 0, 0, -3, -3, 3, 3 };
    uint8_t out[3];

    C6000Slots::pack(symbols, 12, out);
    REQUIRE(out[0] == 0x4B); // 01 00 10 11
    REQUIRE(out[1] == 0x22); // idle: +1 -1 +1 -1
    REQUIRE(out[2] == 0xF5); // 11 11 01 01

    uint8_t idle[4];
    C6000Slots::packIdle(idle, sizeof(idle));
    for (uint8_t b : idle)
        REQUIRE(b == out[1]);
}

TEST_CASE("C6000 slots: dibit maps and idle patterns from the settings",
          "[c6000][symtx]")
{
    const int16_t symbols[] = { 3, 1, -1, -3, 0, 0, 0, 0 };
    uint8_t out[2];

    C6000Slots::pack(symbols, 8, out, CHIP_DIBITS_BINARY, CHIP_IDLE_PLUS1);
    REQUIRE(out[0] == 0xE4); // 11 10 01 00
    REQUIRE(out[1] == 0xAA); // +1 +1 +1 +1

    C6000Slots::pack(symbols, 8, out, CHIP_DIBITS_GRAY, CHIP_IDLE_MINUS1);
    REQUIRE(out[0] == 0xB4); // 10 11 01 00
    REQUIRE(out[1] == 0x55); // -1 -1 -1 -1

    C6000Slots::pack(symbols, 8, out, CHIP_DIBITS_SWAPPED, CHIP_IDLE_OUTER);
    REQUIRE(out[0] == 0x87); // 10 00 01 11
    REQUIRE(out[1] == 0xBB); // +3 -3 +3 -3

    uint8_t idle[3];
    C6000Slots::packIdle(idle, sizeof(idle), CHIP_DIBITS_SWAPPED,
                         CHIP_IDLE_OUTER);
    for (uint8_t b : idle)
        REQUIRE(b == out[1]);
}

TEST_CASE("C6000 slots: interrupt timeout from the settings",
          "[c6000][symtx]")
{
    C6000Slots slots;
    slots.setTimeout(800);
    slots.reset(1000);

    REQUIRE_FALSE(slots.expire(1800));
    REQUIRE(slots.expire(1801));

    // Kept for the next session
    slots.reset(2000);
    REQUIRE_FALSE(slots.expire(2800));
}

TEST_CASE("C6000 slots: modulation scaling", "[c6000][symtx]")
{
    uint8_t out;

    REQUIRE(C6000Slots::scaleModulation(100, 1944, &out) == 0);
    REQUIRE(out == 100);

    // M17 outer symbols, 2400 Hz
    REQUIRE(C6000Slots::scaleModulation(100, 2400, &out) == 0);
    REQUIRE(out == 123);

    // The example pair of RF 10.3: Mod1 / Mod2 0x52 / 0x2A
    REQUIRE(C6000Slots::scaleModulation(0x52, 1800, &out) == 0);
    REQUIRE(out == 0x4C);
    REQUIRE(C6000Slots::scaleModulation(0x2A, 1800, &out) == 0);
    REQUIRE(out == 0x27);
    REQUIRE(C6000Slots::scaleModulation(0x52, 2400, &out) == 0);
    REQUIRE(out == 0x65);
    REQUIRE(C6000Slots::scaleModulation(0x2A, 2400, &out) == 0);
    REQUIRE(out == 0x34);

    // A calibration of 204 or more clips at 2400 Hz
    REQUIRE(C6000Slots::scaleModulation(220, 2400, &out) == -ERANGE);
    REQUIRE(out == 255);
    REQUIRE(C6000Slots::scaleModulation(255, UINT32_MAX, &out) == -ERANGE);
    REQUIRE(out == 255);
}

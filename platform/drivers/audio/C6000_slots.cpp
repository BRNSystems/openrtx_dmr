/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/audio/C6000_slots.hpp"
#include <errno.h>
#include <string.h>

/*
 * Dibit of each symbol, indexed by enum chipDibits, then by (symbol + 3) / 2:
 * -3, -1, +1, +3. The first is ETSI TS 102 361-1, table 10.3 (DMR 4FSK),
 * assumed for the chip's TX RAM; the others are there to test it.
 */
static const uint8_t dibits[C6000Slots::DIBIT_MAPS][4] = {
    { 0x03, 0x02, 0x00, 0x01 }, // ETSI
    { 0x00, 0x01, 0x02, 0x03 }, // Binary
    { 0x00, 0x01, 0x03, 0x02 }, // Gray
    { 0x03, 0x01, 0x00, 0x02 }, // ETSI, bits swapped
};

/*
 * Idle symbols on even and odd positions, indexed by enum chipIdle.
 */
static const int8_t idleSymbols[C6000Slots::IDLE_PATTERNS][2] = {
    { 1, -1 },
    { 1, 1 },
    { -1, -1 },
    { 3, -3 },
};

constexpr size_t C6000Slots::SLOT_SYMBOLS;
constexpr uint32_t C6000Slots::IRQ_TIMEOUT_MS;
constexpr size_t C6000Slots::IDLE_PATTERNS;
constexpr size_t C6000Slots::DIBIT_MAPS;

C6000Slots::C6000Slots() : timeoutMs(IRQ_TIMEOUT_MS)
{
    reset(0);
}

C6000Slots::~C6000Slots()
{
}

void C6000Slots::reset(const uint32_t now)
{
    irqCount = 0;
    lastIrq = now;
    drainCount = 0;
    underrunCount = 0;
    state = State::RUN;
    writeHalf = 0;
    paOn = false;
    stopping = false;
    aborting = false;
}

C6000Slots::Fill C6000Slots::interrupt(const uint32_t now,
                                       const bool dataReady)
{
    lastIrq = now;

    if (state == State::DONE)
        return Fill::NONE;

    if (aborting) {
        state = State::DONE;
        paOn = false;
        return Fill::NONE;
    }

    irqCount += 1;
    writeHalf = (irqCount - 1) % 2;
    if (irqCount >= PA_IRQ)
        paOn = true;

    if (state == State::RUN) {
        if (irqCount < DATA_IRQ)
            return Fill::IDLE;

        if (dataReady)
            return Fill::DATA;

        if (stopping == false) {
            underrunCount += 1;
            return Fill::IDLE;
        }

        state = State::DRAIN;
        drainCount = 0;
    }

    drainCount += 1;
    if (drainCount >= DRAIN_IRQS) {
        state = State::DONE;
        paOn = false;
        return Fill::NONE;
    }

    return Fill::IDLE;
}

void C6000Slots::setTimeout(const uint32_t ms)
{
    timeoutMs = ms;
}

bool C6000Slots::expire(const uint32_t now)
{
    if (state == State::DONE)
        return false;

    if ((now - lastIrq) <= timeoutMs)
        return false;

    state = State::DONE;
    paOn = false;
    return true;
}

void C6000Slots::stop()
{
    stopping = true;
}

void C6000Slots::abort()
{
    aborting = true;
}

void C6000Slots::pack(const int16_t *symbols, const size_t count,
                      uint8_t *out, const uint8_t map, const uint8_t idle)
{
    for (size_t i = 0; i < count; i += 4) {
        uint8_t byte = 0;

        for (size_t j = 0; j < 4; j++) {
            int16_t sym = symbols[i + j];

            if (sym == 0)
                sym = idleSymbols[idle][j % 2];

            byte = (byte << 2) | dibits[map][(sym + 3) / 2];
        }

        out[i / 4] = byte;
    }
}

void C6000Slots::packIdle(uint8_t *out, const size_t len, const uint8_t map,
                          const uint8_t idle)
{
    static const int16_t zeros[4] = { 0, 0, 0, 0 };
    uint8_t byte;

    pack(zeros, 4, &byte, map, idle);
    memset(out, byte, len);
}

int C6000Slots::scaleModulation(const uint8_t cal, const uint32_t targetHz,
                                uint8_t *out)
{
    uint64_t value =
        ((static_cast<uint64_t>(cal) * targetHz) + (CAL_DEVIATION_HZ / 2))
        / CAL_DEVIATION_HZ;

    if (value > UINT8_MAX) {
        *out = UINT8_MAX;
        return -ERANGE;
    }

    *out = static_cast<uint8_t>(value);
    return 0;
}

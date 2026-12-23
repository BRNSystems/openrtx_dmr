/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/audio/C6000_slots.hpp"
#include <errno.h>
#include <string.h>

/*
 * Dibit of each symbol, indexed by (symbol + 3) / 2: -3, -1, +1, +3. ETSI TS
 * 102 361-1, table 10.3 (DMR 4FSK), assumed for the chip's TX RAM.
 */
static const uint8_t dibits[] = { 0x03, 0x02, 0x00, 0x01 };

constexpr size_t C6000Slots::SLOT_SYMBOLS;
constexpr uint32_t C6000Slots::IRQ_TIMEOUT_MS;

C6000Slots::C6000Slots()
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

bool C6000Slots::expire(const uint32_t now)
{
    if (state == State::DONE)
        return false;

    if ((now - lastIrq) <= IRQ_TIMEOUT_MS)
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
                      uint8_t *out)
{
    for (size_t i = 0; i < count; i += 4) {
        uint8_t byte = 0;

        for (size_t j = 0; j < 4; j++) {
            int16_t sym = symbols[i + j];

            // Idle: +1 on even positions, -1 on odd ones
            if (sym == 0)
                sym = ((j % 2) == 0) ? 1 : -1;

            byte = (byte << 2) | dibits[(sym + 3) / 2];
        }

        out[i / 4] = byte;
    }
}

void C6000Slots::packIdle(uint8_t *out, const size_t len)
{
    memset(out, IDLE_BYTE, len);
}

int C6000Slots::scaleModulation(const uint8_t cal, const uint32_t targetHz,
                                uint8_t *out)
{
    uint32_t value = ((cal * targetHz) + (CAL_DEVIATION_HZ / 2))
                   / CAL_DEVIATION_HZ;

    if (value > UINT8_MAX) {
        *out = UINT8_MAX;
        return -ERANGE;
    }

    *out = static_cast<uint8_t>(value);
    return 0;
}

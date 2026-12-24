/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/audio/C6000_halves.hpp"

constexpr uint32_t C6000Halves::STALL_MS;

C6000Halves::C6000Halves() : stallMs(STALL_MS)
{
    reset(0, 0, 0);
}

C6000Halves::~C6000Halves()
{
}

void C6000Halves::reset(const uint32_t now, const uint16_t last0,
                        const uint16_t last1)
{
    lastEvent = now;
    prev0 = last0;
    prev1 = last1;
    lastHalf = 1; // The first alternation gives half 0
}

uint8_t C6000Halves::update(const uint32_t now, const uint16_t last0,
                            const uint16_t last1)
{
    bool changed0 = (last0 != prev0);
    bool changed1 = (last1 != prev1);
    uint8_t half;

    if ((changed0) && (changed1 == false))
        half = 0;
    else if ((changed1) && (changed0 == false))
        half = 1;
    else
        half = 1 - lastHalf;

    lastEvent = now;
    prev0 = last0;
    prev1 = last1;
    lastHalf = half;

    return half;
}

void C6000Halves::setStallTime(const uint32_t ms)
{
    stallMs = ms;
}

bool C6000Halves::stalled(const uint32_t now)
{
    if ((now - lastEvent) <= stallMs)
        return false;

    lastEvent = now;
    return true;
}

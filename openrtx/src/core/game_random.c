/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/game_random.h"

#define SEED_INSTEAD_OF_0 0x9E3779B9U ///< The generator stays at 0.

uint32_t game_random(uint32_t *state, const uint32_t range)
{
    uint32_t x = (*state != 0) ? *state : SEED_INSTEAD_OF_0;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (x >> 8) % range;
}
